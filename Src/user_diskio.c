/**
 ******************************************************************************
  * @file    user_diskio.c
  * @brief   This file includes a diskio driver skeleton to be completed by the user.
  ******************************************************************************
  * This notice applies to any and all portions of this file
  * that are not between comment pairs USER CODE BEGIN and
  * USER CODE END. Other portions of this file, whether 
  * inserted by the user or by software development tools
  * are owned by their respective copyright owners.
  *
  * Copyright (c) 2019 STMicroelectronics International N.V. 
  * All rights reserved.
  *
  * Redistribution and use in source and binary forms, with or without 
  * modification, are permitted, provided that the following conditions are met:
  *
  * 1. Redistribution of source code must retain the above copyright notice, 
  *    this list of conditions and the following disclaimer.
  * 2. Redistributions in binary form must reproduce the above copyright notice,
  *    this list of conditions and the following disclaimer in the documentation
  *    and/or other materials provided with the distribution.
  * 3. Neither the name of STMicroelectronics nor the names of other 
  *    contributors to this software may be used to endorse or promote products 
  *    derived from this software without specific written permission.
  * 4. This software, including modifications and/or derivative works of this 
  *    software, must execute solely and exclusively on microcontroller or
  *    microprocessor devices manufactured by or for STMicroelectronics.
  * 5. Redistribution and use of this software other than as permitted under 
  *    this license is void and will automatically terminate your rights under 
  *    this license. 
  *
  * THIS SOFTWARE IS PROVIDED BY STMICROELECTRONICS AND CONTRIBUTORS "AS IS" 
  * AND ANY EXPRESS, IMPLIED OR STATUTORY WARRANTIES, INCLUDING, BUT NOT 
  * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY, FITNESS FOR A 
  * PARTICULAR PURPOSE AND NON-INFRINGEMENT OF THIRD PARTY INTELLECTUAL PROPERTY
  * RIGHTS ARE DISCLAIMED TO THE FULLEST EXTENT PERMITTED BY LAW. IN NO EVENT 
  * SHALL STMICROELECTRONICS OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT,
  * INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
  * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, 
  * OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF 
  * LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING 
  * NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE,
  * EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
  *
  ******************************************************************************
  */

#ifdef USE_OBSOLETE_USER_CODE_SECTION_0
/* 
 * Warning: the user section 0 is no more in use (starting from CubeMx version 4.16.0)
 * To be suppressed in the future. 
 * Kept to ensure backward compatibility with previous CubeMx versions when 
 * migrating projects. 
 * User code previously added there should be copied in the new user sections before 
 * the section contents can be deleted.
 */
/* USER CODE BEGIN 0 */
/* USER CODE END 0 */
#endif

/* USER CODE BEGIN DECL */

/* Includes ------------------------------------------------------------------*/
#include <string.h>
#include "ff_gen_drv.h"
#include "spi_flash.h"

/* Private typedef -----------------------------------------------------------*/
/* Private define ------------------------------------------------------------*/

/* Private variables ---------------------------------------------------------*/
/* Disk status */
static volatile DSTATUS Stat = STA_NOINIT;

/* USER CODE END DECL */

/* Private function prototypes -----------------------------------------------*/
DSTATUS USER_initialize (BYTE pdrv);
DSTATUS USER_status (BYTE pdrv);
DRESULT USER_read (BYTE pdrv, BYTE *buff, DWORD sector, UINT count);
#if _USE_WRITE == 1
  DRESULT USER_write (BYTE pdrv, const BYTE *buff, DWORD sector, UINT count);  
#endif /* _USE_WRITE == 1 */
#if _USE_IOCTL == 1
  DRESULT USER_ioctl (BYTE pdrv, BYTE cmd, void *buff);
#endif /* _USE_IOCTL == 1 */

Diskio_drvTypeDef  USER_Driver =
{
  USER_initialize,
  USER_status,
  USER_read, 
#if  _USE_WRITE
  USER_write,
#endif  /* _USE_WRITE == 1 */  
#if  _USE_IOCTL == 1
  USER_ioctl,
#endif /* _USE_IOCTL == 1 */
};

/* Private functions ---------------------------------------------------------*/

/**
  * @brief  Initializes a Drive
  * @param  pdrv: Physical drive number (0..)
  * @retval DSTATUS: Operation status
  */
DSTATUS USER_initialize (
	BYTE pdrv           /* Physical drive nmuber to identify the drive */
)
{
  /* USER CODE BEGIN INIT */
  Stat = STA_NOINIT;
  if ( W25QXX_ReadID() != 0x00) {
    Stat &=~STA_NOINIT;
  }
  return Stat;
  /* USER CODE END INIT */
}
 
/**
  * @brief  Gets Disk Status 
  * @param  pdrv: Physical drive number (0..)
  * @retval DSTATUS: Operation status
  */
DSTATUS USER_status (
	BYTE pdrv       /* Physical drive number to identify the drive */
)
{
  /* USER CODE BEGIN STATUS */
  Stat = STA_NOINIT;
  if ( W25QXX_ReadID() != 0x00) {
    Stat &=~STA_NOINIT;
  }
  return Stat;
  /* USER CODE END STATUS */
}

/**
  * @brief  Reads Sector(s) 
  * @param  pdrv: Physical drive number (0..)
  * @param  *buff: Data buffer to store read data
  * @param  sector: Sector address (LBA)
  * @param  count: Number of sectors to read (1..128)
  * @retval DRESULT: Operation result
  */
/* During a trace export the display is idle under the instrument mutex.
 * Use its 8 KiB transfer buffer to combine 512-byte FAT writes. Keep
 * sectors sorted so each contiguous run is one flash read/modify/write.
 * No data is retained across CTRL_SYNC or after the export returns. */
extern uint16_t lcd_buffer[4096];
#define CACHE_SLOTS (sizeof lcd_buffer/SPI_FLASH_SECTOR_SIZE)
static DWORD pending[CACHE_SLOTS];
static unsigned queued;
static int batching,failed;
static BYTE *cache_data(unsigned i)
{
  return (BYTE *)lcd_buffer+i*SPI_FLASH_SECTOR_SIZE;
}
static unsigned cache_index(DWORD sector)
{
  unsigned i=0;
  while(i<queued && pending[i]<sector)i++;
  return i;
}
/* Evict the highest run first. The FAT copies at the start of the
 * volume can then absorb repeated allocation updates until sync. */
static int flush_run(void)
{
  unsigned i=queued-1;
  while(i && pending[i]==pending[i-1]+1)i--;
  if(!W25QXX_Write(cache_data(i),pending[i]*SPI_FLASH_SECTOR_SIZE,
                   (queued-i)*SPI_FLASH_SECTOR_SIZE))failed=1;
  queued=i;
  return !failed;
}
static int flush_sectors(void)
{
  while(queued && !failed)flush_run();
  return !failed;
}
void trace_batch_begin(void)
{
  queued=failed=0;
  batching=1;
}
int trace_batch_end(void)
{
  /* A successful FatFs close always issues CTRL_SYNC. Do not commit
   * leftover dirty sectors from an aborted close. */
  int ok=!failed && !queued;
  queued=failed=batching=0;
  return ok;
}
static int queue_sector(DWORD sector,const BYTE *buff)
{
  unsigned i=cache_index(sector);
  if(failed)return 0;
  if(i==queued || pending[i]!=sector){
    if(queued==CACHE_SLOTS){
      if(!flush_run())return 0;
      i=cache_index(sector);
    }
    if(i<queued){
      memmove(pending+i+1,pending+i,(queued-i)*sizeof *pending);
      memmove(cache_data(i+1),cache_data(i),(queued-i)*SPI_FLASH_SECTOR_SIZE);
    }
    pending[i]=sector;
    queued++;
  }
  memcpy(cache_data(i),buff,SPI_FLASH_SECTOR_SIZE);
  return 1;
}

unsigned flash_boot_header,flash_boot_signature;
DRESULT USER_read (
	BYTE pdrv,      /* Physical drive nmuber to identify the drive */
	BYTE *buff,     /* Data buffer to store read data */
	DWORD sector,   /* Sector address in LBA */
	UINT count      /* Number of sectors to read */
)
{
  /* USER CODE BEGIN READ */
  for(; count>0; count--)
  {
    unsigned slot=cache_index(sector);
    if(failed)return RES_ERROR;
    if(slot<queued && pending[slot]==sector)
      memcpy(buff,cache_data(slot),SPI_FLASH_SECTOR_SIZE);
    else if(!W25QXX_Read(buff,sector*SPI_FLASH_SECTOR_SIZE,SPI_FLASH_SECTOR_SIZE))return RES_ERROR;
    if(sector==0){
      /* The first transfer after switching SPI1 from touch can return
       * all zeros or ones. Repeat once with a fresh chip select before FatFs checks
       * the signature. Never invent header bytes or format the drive. */
      if((buff[0]==0 || buff[0]==0xff) && buff[510]==buff[0] && buff[511]==buff[0] &&
         !W25QXX_Read(buff,0,SPI_FLASH_SECTOR_SIZE))return RES_ERROR;
      flash_boot_header=buff[0];
      flash_boot_signature=buff[510]|(buff[511]<<8);
    }
    sector++;
    buff += SPI_FLASH_SECTOR_SIZE;
  }
  return RES_OK;
  /* USER CODE END READ */
}

/**
  * @brief  Writes Sector(s)  
  * @param  pdrv: Physical drive number (0..)
  * @param  *buff: Data to be written
  * @param  sector: Sector address (LBA)
  * @param  count: Number of sectors to write (1..128)
  * @retval DRESULT: Operation result
  */
#if _USE_WRITE == 1
DRESULT USER_write (
	BYTE pdrv,          /* Physical drive nmuber to identify the drive */
	const BYTE *buff,   /* Data to be written */
	DWORD sector,       /* Sector address in LBA */
	UINT count          /* Number of sectors to write */
)
{ 
  /* USER CODE BEGIN WRITE */
  /* USER CODE HERE */
  for(; count>0; count--)
  {
    if(batching){
      if(!queue_sector(sector,buff))return RES_ERROR;
    }else if(!W25QXX_Write((uint8_t *)buff,sector*SPI_FLASH_SECTOR_SIZE,SPI_FLASH_SECTOR_SIZE))return RES_ERROR;
    sector++;
    buff += SPI_FLASH_SECTOR_SIZE;
  }
  return RES_OK;
  /* USER CODE END WRITE */
}
#endif /* _USE_WRITE == 1 */

/**
  * @brief  I/O control operation  
  * @param  pdrv: Physical drive number (0..)
  * @param  cmd: Control code
  * @param  *buff: Buffer to send/receive control data
  * @retval DRESULT: Operation result
  */
#if _USE_IOCTL == 1
DRESULT USER_ioctl (
	BYTE pdrv,      /* Physical drive nmuber (0..) */
	BYTE cmd,       /* Control code */
	void *buff      /* Buffer to send/receive control data */
)
{
  /* USER CODE BEGIN IOCTL */
  DRESULT res = RES_ERROR;
  if (Stat & STA_NOINIT) return RES_NOTRDY;
  switch(cmd)
  {
  case CTRL_SYNC:
    res = flush_sectors()?RES_OK:RES_ERROR;
    break;
  case GET_SECTOR_SIZE:
    *(WORD*)buff  = SPI_FLASH_SECTOR_SIZE;
    res = RES_OK;
    break;
  case GET_BLOCK_SIZE:
    *(WORD*)buff  = SPI_FLASH_BLOCK_SIZE;
    res = RES_OK;
    break;
  case GET_SECTOR_COUNT:
    *(DWORD*)buff = SPI_FLASH_SECTOR_COUNT;
    res = RES_OK;
    break;
  default:
    res = RES_PARERR;
    break;
  }
  return res;
  /* USER CODE END IOCTL */
}
#endif /* _USE_IOCTL == 1 */

/************************ (C) COPYRIGHT STMicroelectronics *****END OF FILE****/

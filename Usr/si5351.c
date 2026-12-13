/*
 * Copyright (c) 2014-2015, TAKAHASHI Tomohiro (TTRFTECH)
 * All rights reserved.
 *
 * This is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3, or (at your option)
 * any later version.
 *
 * The software is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with GNU Radio; see the file COPYING.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street,
 * Boston, MA 02110-1301, USA.
 */
#include <string.h>
#include "board.h"
#include "si5351.h"
#include "nanovna.h"
#include "cmsis_os.h"

#define SI5351_I2C_ADDR    (0x60)

extern void tlv320aic3204_set_gain(int lgain, int rgain);

/*
=======================================
    si5351 写单个寄存器
=======================================
*/
static int si5351_write(uint8_t reg, uint8_t dat)
{
  return i2c_write_reg(SI5351_I2C_ADDR, reg, dat);
}

/*
=======================================
    si5351 写多个寄存器
=======================================
*/
static int si5351_bulk_write(const uint8_t *buf, int len)
{
  return i2c_write_regs(SI5351_I2C_ADDR, buf[0], (uint8_t *)&buf[1], len-1);
}

/*
=======================================
    初始化写入的寄存器值 Floor 向下取整
    小数分频模式
    P3 20bit = c
    P2 20bit = 128 * b - c * floor(128*b/c)
    P1 18bit = 128 * a - c * floor(128*b/c) - 512
    P3 = 1
    P2 = 0;
    P1 = (32/2 - 2)*256 = 14*256, a = 32
    倍频和分频系数都为 a+b/c
    说明：
    VCO frequency in the range of 600 to 900 MHz.
    Either of these two VCO frequencies can be divided down  between 500 kHz and 200 MHz. 
    有效系数 4, 6, 8, and any fractional value between 8 + 1/1,048,575 and 900 + 0/1.
=======================================
*/
// length, register addr, data, ...
const uint8_t si5351_configs[] = {
  2, SI5351_REG_3_OUTPUT_ENABLE_CONTROL, 0xff,  // 关闭所有输出
  4, SI5351_REG_16_CLK0_CONTROL, SI5351_CLK_POWERDOWN, SI5351_CLK_POWERDOWN, SI5351_CLK_POWERDOWN,  // 关闭所有CLK电源
  2, SI5351_REG_183_CRYSTAL_LOAD, SI5351_CRYSTAL_LOAD_8PF,  // 为什么，修改后有问题
  // setup PLLA (26MHz * 32 = 832MHz, 32/2-2=14) a =32
  9, SI5351_REG_26_PLL_A, /*P3*/0, 1, /*P1*/0, 14, 0, /*P3/P2*/0, 0, 0,  // Multisynth NA => PLLA
  9, SI5351_REG_34_PLL_B, /*P3*/0, 1, /*P1*/0, 14, 0, /*P3/P2*/0, 0, 0,  // Multisynth NB => PLLB
  // RESET PLLA PLLB
  2, SI5351_REG_177_PLL_RESET, SI5351_PLL_RESET_A | SI5351_PLL_RESET_B,
  // setup multisynth (832MHz / 104 = 8MHz, 104/2-2=50) a = 104
  9, SI5351_REG_58_MULTISYNTH2, /*P3*/0, 1, /*P1*/0, 50, 0, /*P2|P3*/0, 0, 0,  
  // 只打开 CLK2 输出 8MHz PLLB Select MultiSynth 2 as the source for CLK2. 可选输出关闭=(1 << 7)
  2, SI5351_REG_18_CLK2_CONTROL, SI5351_CLK_DRIVE_STRENGTH_2MA | SI5351_CLK_INPUT_MULTISYNTH_N | SI5351_CLK_INTEGER_MODE | SI5351_CLK_PLL_SELECT_B,
  2, SI5351_REG_3_OUTPUT_ENABLE_CONTROL, 0xfb,  /* CLK2 only until mode restore */
  0 // sentinel
};

/*
=======================================
    si5351 初始化
    只打开 CLK2 输出 8MHz
=======================================
*/
static uint8_t divider_bytes[3][8], clock_control[3];
static uint8_t divider_valid, control_valid;

void si5351_init(void)
{
  divider_valid = control_valid = 0;
  const uint8_t *p = si5351_configs;
  while (*p) {
    uint8_t len = *p++;
    si5351_bulk_write(p, len);
    p += len;
  }
}

/*
=======================================
    si5351 关闭输出
=======================================
*/
void si5351_disable_output(void)
{
  control_valid = 0;
  uint8_t reg[4];
  si5351_write(SI5351_REG_3_OUTPUT_ENABLE_CONTROL, 0xff);
  reg[0] = SI5351_REG_16_CLK0_CONTROL;
  reg[1] = SI5351_CLK_POWERDOWN;
  reg[2] = SI5351_CLK_POWERDOWN;
  reg[3] = SI5351_CLK_POWERDOWN;
  si5351_bulk_write(reg, 4);
}

/*
=======================================
    si5351 打开输出
=======================================
*/
uint8_t rf_output_mask=0xfc;
void si5351_enable_output(void)
{
  // si5351_write(SI5351_REG_3_OUTPUT_ENABLE_CONTROL, 0x00);
  si5351_write(SI5351_REG_3_OUTPUT_ENABLE_CONTROL, rf_output_mask);
}

/*
=======================================
    si5351 PLL 复位
=======================================
*/
void si5351_reset_pll(void)
{
  // si5351_write(SI5351_REG_177_PLL_RESET, SI5351_PLL_RESET_A | SI5351_PLL_RESET_B);
  si5351_write(SI5351_REG_177_PLL_RESET, 0xAC);
}

/*
=======================================
    si5351 配置 PLL
=======================================
*/
void si5351_setupPLL(uint8_t pll, /* SI5351_PLL_A or SI5351_PLL_B */
                     uint8_t     mult,  // a
                     uint32_t    num,   // b
                     uint32_t    denom) // c
{
  /* Get the appropriate starting point for the PLL registers */
  const uint8_t pllreg_base[] = {
    SI5351_REG_26_PLL_A,
    SI5351_REG_34_PLL_B
  };
  uint32_t P1;
  uint32_t P2;
  uint32_t P3;

  /* Feedback Multisynth Divider Equation
   * where: a = mult, b = num and c = denom
   * P1 register is an 18-bit value using following formula:
   * 	P1[17:0] = 128 * mult + floor(128*(num/denom)) - 512
   * P2 register is a 20-bit value using the following formula:
   * 	P2[19:0] = 128 * num - denom * floor(128*(num/denom))
   * P3 register is a 20-bit value using the following formula:
   * 	P3[19:0] = denom
   */

  /* Set the main PLL config registers */
  if (num == 0)
  {
    /* Integer mode */
    P1 = 128 * mult - 512;
    P2 = 0;
    P3 = 1;
  }
  else
  {
    /* Fractional mode */
    //P1 = (uint32_t)(128 * mult + floor(128 * ((float)num/(float)denom)) - 512);
    P1 = 128 * mult + ((128 * num) / denom) - 512;
    //P2 = (uint32_t)(128 * num - denom * floor(128 * ((float)num/(float)denom)));
    P2 = 128 * num - denom * ((128 * num) / denom);
    P3 = denom;
  }

  /* The datasheet is a nightmare of typos and inconsistencies here! */
  uint8_t reg[9];
  reg[0] = pllreg_base[pll];
  reg[1] = (P3 & 0x0000FF00) >> 8;
  reg[2] = (P3 & 0x000000FF);
  reg[3] = (P1 & 0x00030000) >> 16;
  reg[4] = (P1 & 0x0000FF00) >> 8;
  reg[5] = (P1 & 0x000000FF);
  reg[6] = ((P3 & 0x000F0000) >> 12) | ((P2 & 0x000F0000) >> 16);
  reg[7] = (P2 & 0x0000FF00) >> 8;
  reg[8] = (P2 & 0x000000FF);
  si5351_bulk_write(reg, 9);
}

/*
=======================================
    si5351 配置分频比
=======================================
*/
void 
si5351_setupMultisynth(uint8_t     output,
                       uint8_t     pllSource,
                       uint32_t    div, // a 4,6,8, 8+ ~ 900
                       uint32_t    num, // b
                       uint32_t    denom, // c
                       uint32_t    rdiv, // SI5351_R_DIV_1~128
                       uint8_t     drive_strength)
{
  /* Get the appropriate starting point for the PLL registers */
  const uint8_t msreg_base[] = {
    SI5351_REG_42_MULTISYNTH0,
    SI5351_REG_50_MULTISYNTH1,
    SI5351_REG_58_MULTISYNTH2,
  };
  const uint8_t clkctrl[] = {
    SI5351_REG_16_CLK0_CONTROL,
    SI5351_REG_17_CLK1_CONTROL,
    SI5351_REG_18_CLK2_CONTROL
  };
  uint8_t dat;

  uint32_t P1;
  uint32_t P2;
  uint32_t P3;
  uint32_t div4 = 0;

  /* Output Multisynth Divider Equations
   * where: a = div, b = num and c = denom
   * P1 register is an 18-bit value using following formula:
   *    P1[17:0] = 128 * a + floor(128*(b/c)) - 512
   * P2 register is a 20-bit value using the following formula:
   *    P2[19:0] = 128 * b - c * floor(128*(b/c))
   * P3 register is a 20-bit value using the following formula:
   *    P3[19:0] = c
   */
  /* Set the main PLL config registers */
  if (div == 4) {
    div4 = SI5351_DIVBY4;
    P1 = P2 = 0;
    P3 = 1;
  } else if (num == 0) {
    /* Integer mode */
    P1 = 128 * div - 512;
    P2 = 0;
    P3 = 1;
  } else {
    /* Fractional mode */
    P1 = 128 * div + ((128 * num) / denom) - 512;
    P2 = 128 * num - denom * ((128 * num) / denom);
    P3 = denom;
  }

  /* Set the MSx config registers */
  uint8_t reg[9];
  reg[0] = msreg_base[output];
  reg[1] = (P3 & 0x0000FF00) >> 8;
  reg[2] = (P3 & 0x000000FF);
  reg[3] = ((P1 & 0x00030000) >> 16) | div4 | rdiv;
  reg[4] = (P1 & 0x0000FF00) >> 8;
  reg[5] = (P1 & 0x000000FF);
  reg[6] = ((P3 & 0x000F0000) >> 12) | ((P2 & 0x000F0000) >> 16);
  reg[7] = (P2 & 0x0000FF00) >> 8;
  reg[8] = (P2 & 0x000000FF);
  uint8_t bit = 1u << output;
  if (!rf_skip_redundant || !(divider_valid & bit) ||
      memcmp(divider_bytes[output], &reg[1], 8)) {
    if (si5351_bulk_write(reg, 9)) {
      memcpy(divider_bytes[output], &reg[1], 8);
      divider_valid |= bit;
    } else divider_valid &= ~bit;
  }

  /* Configure the clk control and enable the output */
  dat = drive_strength | SI5351_CLK_INPUT_MULTISYNTH_N;
  if (pllSource == SI5351_PLL_B)
    dat |= SI5351_CLK_PLL_SELECT_B;
  if (num == 0)
    dat |= SI5351_CLK_INTEGER_MODE;
  if (!rf_skip_redundant || !(control_valid & bit) || clock_control[output] != dat) {
    if (si5351_write(clkctrl[output], dat)) {
      clock_control[output] = dat;
      control_valid |= bit;
    } else control_valid &= ~bit;
  }
}

/*
=======================================
    
=======================================
*/
/* Last continued-fraction convergent that fits the Si5351 20-bit
 * denominator, as in 1.0.5. Dropping low bits biases the high harmonics. */
static void reduce_ratio(unsigned *num, unsigned *den)
{
  unsigned n=*num,d=*den;
  if(d < (1u<<20))return;
  unsigned p=1,q=0,prev_p=0,prev_q=1;
  while(d){
    unsigned a=n/d, r=n%d, next=a*q+prev_q;
    if(next >= (1u<<20))break;
    prev_q=q; q=next;
    next=a*p+prev_p; prev_p=p; p=next;
    n=d; d=r;
  }
  *num=p; *den=q;
}

#define XTALFREQ 26000000L
#define PLL_N 32
#define PLLFREQ (XTALFREQ * PLL_N)

/*
=======================================
    si5351 配置输出频率，倍频不变
=======================================
*/
void
si5351_set_frequency_fixedpll(int channel, int pll, int pllfreq, int freq,
                              uint32_t rdiv, uint8_t drive_strength)
{
  int32_t div = pllfreq / freq; // range: 8 ~ 1800
  unsigned num=pllfreq-freq*div, denom=freq;
  reduce_ratio(&num,&denom);
  si5351_setupMultisynth(channel, pll, div, num, denom, rdiv, drive_strength);
}

#define CLK2_FREQUENCY 8000000L

/* HW3.1 v1.0.5 default 280 MHz crossover. Limits are inclusive.
 * CLK1 excites the DUT, CLK0 supplies the offset LO. Equal gain on both
 * codec inputs, in half-dB steps. Keep the DSP's configured IF. */
typedef struct {
  uint32_t last;
  uint16_t quantum;
  uint8_t tx, lo, tx_div, lo_div, gain, lo_drive;
} rf_band_t;

static const rf_band_t bands[] = {
  { 100000000,  1, 1, 1,0,0, 0,3}, /* fixed 832 MHz PLL */
  { 130000000,  1, 1, 1,8,8, 0,3},
  { 180000000,  1, 1, 1,6,6, 0,3},
  { 280000000,  1, 1, 1,4,4, 0,3},
  { 460000000,  1, 3, 5,6,8,40,2},
  { 600000000,  1, 3, 5,4,6,40,2},
  { 840000000,  1, 3, 5,4,6,50,2},
  {1200000000,  1, 5, 7,4,6,70,3},
  {1400000000,  1, 5, 7,4,4,70,3},
  {1960000000,252, 7, 9,4,4,85,3},
  {2520000000u,396,9,11,4,4,90,3},
  {STOP_MAX,   528,11,12,4,4,95,3}
};

/* Divide only after multiplication so the harmonic preserves the IF. */
static uint32_t harmonic_pll(unsigned ch, uint32_t hz, unsigned harmonic,
                             unsigned div, unsigned drive)
{
  uint64_t product=(uint64_t)hz*div;
  unsigned den=XTALFREQ*harmonic;
  unsigned mult=product/den, rem=product%den;
  reduce_ratio(&rem,&den);
  unsigned pll=ch?SI5351_PLL_B:SI5351_PLL_A;
  si5351_setupPLL(pll,mult,rem,den);
  si5351_setupMultisynth(ch,pll,div,0,1,SI5351_R_DIV_1,drive);
  return product/harmonic;
}

void si5351_set_frequency_with_offset_expand(uint32_t freq, int offset)
{
  static const rf_band_t *previous;
  if(offset<=-10000 || offset>100000)offset=5000;
  const rf_band_t *b=bands;
  while(freq>b->last && b->last<STOP_MAX)++b;
  freq-=freq%b->quantum;
  if(previous!=b){
    divider_valid=control_valid=0;
    si5351_disable_output();
  }
  if(!b->tx_div){
    unsigned shift=freq<=500000?6:freq<=4000000?3:0;
    if(previous!=b){
      si5351_setupPLL(SI5351_PLL_A,32,0,1);
      si5351_setupPLL(SI5351_PLL_B,32,0,1);
      si5351_set_frequency_fixedpll(2,SI5351_PLL_B,PLLFREQ,CLK2_FREQUENCY,0,0);
    }
    si5351_set_frequency_fixedpll(0,SI5351_PLL_A,PLLFREQ,(freq+offset)<<shift,shift<<4,3);
    si5351_set_frequency_fixedpll(1,SI5351_PLL_A,PLLFREQ,freq<<shift,shift<<4,3);
  }else{
    harmonic_pll(0,freq+offset,b->lo,b->lo_div,b->lo_drive);
    unsigned clock=harmonic_pll(1,freq,b->tx,b->tx_div,3);
    si5351_set_frequency_fixedpll(2,SI5351_PLL_B,clock,CLK2_FREQUENCY,0,0);
  }
  if(previous!=b){
    previous=b;
    si5351_reset_pll();
    si5351_enable_output();
    if (rf_pll_wait_ms == RF_POLL_LOCK) {
      uint32_t start = HAL_GetTick();
      uint8_t mask = b->tx_div ? 0xe0 : 0xa0; /* SYS_INIT and active PLLs */
      int clear_reads = 0;
      ++rf_lock_checks;
      while (HAL_GetTick() - start < 40) {
        uint8_t status;
        if (i2c_read_regs(SI5351_I2C_ADDR, 0, &status, 1) && !(status & mask)) {
          if (++clear_reads == 2) break;
        } else clear_reads = 0;
        osDelay(1);
      }
      if (clear_reads < 2) ++rf_lock_timeouts;
      uint32_t elapsed = HAL_GetTick() - start;
      if (elapsed > rf_lock_max_ms) rf_lock_max_ms = elapsed;
    } else if (rf_pll_wait_ms) osDelay(rf_pll_wait_ms);
  }

  tlv320aic3204_set_gain(b->gain,b->gain);
}

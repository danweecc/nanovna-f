/* NanoVNA-F internal settings/calibration storage.
 * Based on flash.c by huanglong (2019-06-03), with bounded writes and validation.
 * Base format 0x4e460201 is deliberately distinct from the stock/public format.
 */
#include "system.h"
#include "board.h"
#include "FreeRTOS.h"
#include "task.h"
#include "nanovna.h"
#include "antenna.h"
#include <string.h>
#include <math.h>

#define FLASH_PAGESIZE 0x800u
#define STORAGE_START 0x08075000u
/* Two 2 KiB pages per reference, immediately below configuration storage. */
#define REF_START (STORAGE_START - 4*FLASH_PAGESIZE)
#define SESSION_COPY_SIZE (4*FLASH_PAGESIZE)
#define SESSION_START (REF_START-2*SESSION_COPY_SIZE)
#define MODE_REF_START (SESSION_START-4*FLASH_PAGESIZE)
#define REF_OWNER 0x32464e56u
#define STORAGE_END   0x08080000u
#define SLOT_SIZE     0x1800u
#define SLOT_START    (STORAGE_START + FLASH_PAGESIZE)
_Static_assert(sizeof(config_t) <= FLASH_PAGESIZE, "config exceeds page");
_Static_assert(sizeof(properties_t) <= SLOT_SIZE, "calibration exceeds slot");
_Static_assert(sizeof(config_t) % 4 == 0 && sizeof(properties_t) % 4 == 0, "record alignment");
_Static_assert(SLOT_START + SAVEAREA_MAX * SLOT_SIZE == STORAGE_END, "storage layout");

int16_t lastsaveid = 0;

static uint32_t checksum(const void *record, size_t length)
{
  const uint32_t *p = record;
  uint32_t sum = 0;
  while (length) { sum ^= *p++; length -= 4; }
  return sum;
}

static const properties_t *slot(int id)
{
  if (id < 0 || id >= SAVEAREA_MAX) return NULL;
  return (const properties_t *)(SLOT_START + (unsigned)id * SLOT_SIZE);
}

const void *cal_slot_address(int id){return slot(id);}

static int valid_config(const config_t *p)
{
  return p->magic == CONFIG_MAGIC && checksum(p, sizeof(*p)) == 0 &&
    p->light_theme < THEME_COUNT && p->brightness >= 1 && p->brightness <= 100 &&
    p->default_loadcal >= -1 && p->default_loadcal < SAVEAREA_MAX &&
    p->touch_cal[2] != 0 && p->touch_cal[3] != 0;
}

/* Old records use eight bytes per marker. Convert forwards in place. */
void migrate_markers(marker_t *bank,unsigned count)
{
  for(unsigned i=0;i<count;i++){
    old_marker_t old;
    memcpy(&old,(uint8_t *)bank+i*sizeof old,sizeof old);
    bank[i]=(marker_t){old.enabled,old.index,old.frequency};
  }
  memset(bank+count,0,(MARKER_COUNT-count)*sizeof *bank);
}
static int valid_properties(const properties_t *p)
{
  if (!p) return 0;
  const int slots = p->magic==CONFIG_MAGIC ? 4 : p->magic==OLD_PROP_MAGIC ? 7 : MARKER_COUNT;
  const int legacy=slots!=MARKER_COUNT;
  const size_t tail = offsetof(properties_t, _markers) + slots * (legacy?sizeof(old_marker_t):sizeof(marker_t));
  int selected;
  memcpy(&selected, (const uint8_t *)p + tail, sizeof selected);
  if ((!legacy && p->magic != PROP_MAGIC) || checksum(p, tail+8) != 0 ||
      p->_sweep_points < 2 || p->_sweep_points > SWEEP_POINTS ||
      selected < -1 || selected >= slots || !isfinite(p->_electrical_delay)) return 0;
  if (p->_frequency0 < START_MIN || p->_frequency0 > STOP_MAX) return 0;
  if (p->_frequency1 && p->_frequency1 <= STOP_MAX) {
    if (p->_frequency1 < p->_frequency0 || p->_frequency1 > STOP_MAX) return 0;
  } else {
    int64_t span = 0u-p->_frequency1;
    if (p->_frequency0 - span/2 < START_MIN || p->_frequency0 + span/2 > STOP_MAX) return 0;
  }
  uint32_t previous = START_MIN;
  for (unsigned i = 0; i < p->_sweep_points; ++i) {
    uint32_t frequency = p->_frequencies[i];
    if (frequency < previous || frequency > STOP_MAX) return 0;
    previous = frequency;
  }
  for (unsigned i = 0; i < TRACES_MAX; ++i) {
    const trace_t *t = &p->_trace[i];
    if (t->type >= TRC_COUNT || t->channel > 1 || t->enabled > 1 ||
        t->polar != (t->type == TRC_SMITH || t->type == TRC_POLAR) ||
        !isfinite(t->scale) || t->scale <= 0 || !isfinite(t->refpos)) return 0;
  }
  for (int i = 0; i < slots; ++i) {
    if(legacy){
      old_marker_t old;
      memcpy(&old,(const uint8_t *)p->_markers+i*sizeof old,sizeof old);
      if((unsigned)old.enabled>1 || (unsigned)old.index>=p->_sweep_points)return 0;
    }else if ((unsigned)p->_markers[i].enabled>1 || (unsigned)p->_markers[i].index>=p->_sweep_points)return 0;
  }
  return 1;
}

#ifndef NANOVNA_CAL_STORAGE_READONLY
static int erase_page(uint32_t address)
{
  FLASH_EraseInitTypeDef erase = {0};
  uint32_t error;
  if (address < MODE_REF_START || address >= STORAGE_END || address % FLASH_PAGESIZE) return -1;
  erase.TypeErase = FLASH_TYPEERASE_PAGES;
  erase.PageAddress = address;
  erase.NbPages = 1;
  return HAL_FLASHEx_Erase(&erase, &error) == HAL_OK ? 0 : -1;
}

static int write_record(uint32_t address, const void *record, size_t length)
{
  const uint16_t *src = record;
  int result = -1;
  if (address < MODE_REF_START || address >= STORAGE_END || address % FLASH_PAGESIZE ||
      !length || length % 4 || length > STORAGE_END - address) return -1;
  taskENTER_CRITICAL();
  if (HAL_FLASH_Unlock() != HAL_OK) goto done;
  unsigned reserved=address>=SESSION_START && address<REF_START?SESSION_COPY_SIZE:FLASH_PAGESIZE;
  size_t erase_length=address<STORAGE_START?reserved:length;
  for (uint32_t page = address; page < address + erase_length; page += FLASH_PAGESIZE)
    if (erase_page(page)) goto lock;
  if(address<STORAGE_START){
    /* Claim a blank page before writing payload; interrupted payloads are retryable. */
    uint32_t tag=address+reserved-4;
    if(HAL_FLASH_Program(FLASH_TYPEPROGRAM_HALFWORD,tag,(uint16_t)REF_OWNER)!=HAL_OK ||
       HAL_FLASH_Program(FLASH_TYPEPROGRAM_HALFWORD,tag+2,REF_OWNER>>16)!=HAL_OK)goto lock;
  }
  /* Commit magic last: an interrupted record remains invalid. */
  for (size_t offset = 4; offset < length; offset += 2)
    if (HAL_FLASH_Program(FLASH_TYPEPROGRAM_HALFWORD, address + offset, src[offset/2]) != HAL_OK) goto lock;
  if (memcmp((const void *)(address + 4), src + 2, length - 4) != 0) goto lock;
  for (size_t offset = 0; offset < 4; offset += 2)
    if (HAL_FLASH_Program(FLASH_TYPEPROGRAM_HALFWORD, address + offset, src[offset/2]) != HAL_OK) goto lock;
  result = memcmp((const void *)address, record, length) == 0 ? 0 : -1;
lock:
  HAL_FLASH_Lock();
done:
  taskEXIT_CRITICAL();
  return result;
}
#endif

static const uint32_t *ref_page(unsigned slot,unsigned copy)
{
  if(slot>=3)return (const uint32_t *)(MODE_REF_START+((slot-3)*2+copy)*FLASH_PAGESIZE);
  if(slot==2)return (const uint32_t *)(SESSION_START+copy*SESSION_COPY_SIZE);
  return (const uint32_t *)(REF_START+(slot*2+copy)*FLASH_PAGESIZE);
}

int ref_flash_owned(unsigned slot,unsigned copy)
{
  unsigned reserved=slot==2?SESSION_COPY_SIZE:FLASH_PAGESIZE;
  return slot<=3 && copy<2 && ref_page(slot,copy)[reserved/4-1]==REF_OWNER;
}

const void *mode_ref_page(unsigned slot,unsigned copy)
{
  return ref_flash_owned(slot,copy)?ref_page(slot,copy):NULL;
}

int ref_flash_io(unsigned slot,unsigned copy,void *data,unsigned size,int write)
{
  unsigned reserved=slot==2?SESSION_COPY_SIZE:FLASH_PAGESIZE;
  if(slot>3 || copy>=2 || !size || size>reserved-4 || size%4)return 0;
  const uint32_t *page=ref_page(slot,copy);
  int owned=ref_flash_owned(slot,copy);
  if(!write){
    if(!owned || *page==0xffffffffu)return 0;
    memcpy(data,page,size);
    return 1;
  }
#ifdef NANOVNA_CAL_STORAGE_READONLY
  return 0;
#else
  if(!owned){
    for(unsigned i=0;i<reserved/4-1;i++)if(page[i]!=0xffffffffu)return 0;
    uint32_t tag=page[reserved/4-1];
    if(tag!=0xffffffffu && tag!=(0xffff0000u|(uint16_t)REF_OWNER))return 0;
  }
  return write_record((uint32_t)page,data,size)==0;
#endif
}

/* The scale follows the legacy config record in the same settings page.
 * Older records and their checksum remain readable without conversion. */
typedef struct {
  config_t config;
  uint16_t low, high;
  uint32_t scale_tag;
} display_record_t;
_Static_assert(sizeof(display_record_t)<=FLASH_PAGESIZE,"display record fits settings page");

static uint32_t scale_tag(unsigned low,unsigned high,unsigned manual)
{
  return 0x53575200u ^ (low<<16) ^ (high<<1) ^ (manual ? 0xa5a50001u : 0u);
}

void swr_scale_restore(void)
{
  const display_record_t *r=(const void *)STORAGE_START;
  unsigned manual=r->scale_tag&1;
  if(valid_config(&r->config) && r->low>=10 && r->high<=999 && r->low<r->high &&
     r->scale_tag==scale_tag(r->low,r->high,manual)){
    antenna_low=r->low;
    antenna_high=r->high;
    antenna_scale=manual;
  }
}

int config_save(void)
{
#ifdef NANOVNA_CAL_STORAGE_READONLY
  return -1;
#else
  config.magic = CONFIG_MAGIC;
  config.checksum = 0;
  config.checksum = checksum(&config, sizeof config);
  if (!valid_config(&config)) return -1;
  display_record_t record={config,antenna_low,antenna_high,
    scale_tag(antenna_low,antenna_high,antenna_scale)};
  if(!memcmp((const void *)STORAGE_START,&record,sizeof record))return 0;
  return write_record(STORAGE_START,&record,sizeof record);
#endif
}

int config_recall(void)
{
  const config_t *src = (const config_t *)STORAGE_START;
  if (!valid_config(src)) return -1;
  memcpy(&config, src, sizeof config);
  return 0;
}

int caldata_save(int id)
{
#ifdef NANOVNA_CAL_STORAGE_READONLY
  (void)id;
  return -1;
#else
  const properties_t *dest = slot(id);
  if (!dest) return -1;
  if(antenna_dense_count){
    unsigned bytes=antenna_encode_slot(lcd_buffer);
    if(bytes!=SLOT_SIZE || write_record((uint32_t)dest,lcd_buffer,bytes))return -1;
    lastsaveid=id;cal_source=id+1;
    return 0;
  }
  /* Preserve active coefficients before erasing a recalled slot. */
  if (active_props != &current_props)
    memcpy(current_props._cal_data, active_props->_cal_data, sizeof current_props._cal_data);
  active_props = &current_props;
  current_props.magic = PROP_MAGIC;
  current_props.checksum = 0;
  current_props.checksum = checksum(&current_props, sizeof current_props);
  if (!valid_properties(&current_props) ||
      write_record((uint32_t)dest, &current_props, sizeof current_props)) return -1;
  active_props = (properties_t *)dest;
  lastsaveid = id;cal_source=id+1;
  return 0;
#endif
}

int caldata_recall(int id)
{
  const properties_t *src = slot(id);
  if(src && ((uint32_t)src->magic==ANTENNA_SLOT_MAGIC || (uint32_t)src->magic==OLD_ANTENNA_SLOT_MAGIC)){
    if(!antenna_decode_slot(src))return -1;
    lastsaveid=id;cal_source=id+1;return 0;
  }
  if (!valid_properties(src)) return -1;
  cal_forget_age();
  antenna_leave_dense();
  if (src->magic != PROP_MAGIC) {
    unsigned count=src->magic==CONFIG_MAGIC?4:7;
    size_t tail = offsetof(properties_t, _markers) + count*sizeof(old_marker_t);
    memset(&current_props, 0, sizeof current_props);
    memcpy(&current_props, src, tail);
    migrate_markers(markers,count);
    memcpy(&active_marker, (const uint8_t *)src + tail, sizeof active_marker);
    current_props.magic = PROP_MAGIC;
  } else {
    memcpy(&current_props, src, sizeof current_props);
  }
  previous_marker = -1;
  // Older slots may enable several traces. Use the first visible one.
  int selected = -1;
  for (int t = 0; t < TRACES_MAX; t++) {
    if (trace[t].enabled && selected < 0)
      selected = t;
    else
      trace[t].enabled = FALSE;
  }
  uistat.current_trace = selected < 0 ? 0 : selected;
  active_props = (properties_t *)src;
  lastsaveid = id;cal_source=id+1;
  return 0;
}

const properties_t *caldata_ref(int id)
{
  const properties_t *src = slot(id);
  return valid_properties(src) ? src : NULL;
}

int clear_all_config_prop_data(void)
{
#ifdef NANOVNA_CAL_STORAGE_READONLY
  return -1;
#else
  int result = -1;
  if (active_props != &current_props)
    memcpy(current_props._cal_data, active_props->_cal_data, sizeof current_props._cal_data);
  active_props = &current_props;
  taskENTER_CRITICAL();
  if (HAL_FLASH_Unlock() != HAL_OK) goto done;
  for (uint32_t page = STORAGE_START; page < STORAGE_END; page += FLASH_PAGESIZE)
    if (erase_page(page)) goto lock;
  cal_source=0;
  result = 0;
lock:
  HAL_FLASH_Lock();
done:
  taskEXIT_CRITICAL();
  return result;
#endif
}

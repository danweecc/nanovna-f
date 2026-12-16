/* Session files alternate on the same external FAT volume as reference traces.
 * The sweep/UI mutex also protects the shared LCD transfer buffer. */
extern uint32_t HAL_GetTick(void);
extern uint8_t marker_tracking, search_minimum;
extern int32_t frequency_offset;
uint32_t session_generation;
uint8_t session_io_error, session_restoring;
static uint8_t session_ready;
static uint32_t saved_signature, last_check;

typedef struct {
  uint32_t hz[MARKER_COUNT];
  uint8_t kind, count, excluded, valid;
} marker_set_t;
static marker_set_t marker_sets[3];

int marker_set_used(int slot){return marker_sets[slot].valid;}
void marker_set_action(int item)
{
  marker_set_t *s=&marker_sets[item%3];
  marker_t *bank=antenna_marker_bank();
  if(item>=3){
    for(int m=0;m<MARKER_COUNT;m++)
      s->hz[m]=bank[m].enabled && !antenna_marker_is_auto(m)?bank[m].frequency:0;
    s->kind=antenna_auto_kind;s->count=antenna_auto_count;
    s->excluded=excluded_auto_slots;s->valid=1;
    session_poll(1);
  }else if(s->valid){
    auto_mask=0;
    active_marker=previous_marker=-1;
    memset(bank,0,sizeof(marker_t)*MARKER_COUNT);
    for(int m=0;m<MARKER_COUNT;m++)
      if(s->hz[m])pin_frequency(m,s->hz[m]);
    antenna_auto_kind=s->kind;antenna_auto_count=s->count;
    excluded_auto_slots=s->excluded;
  }
}

typedef struct {
  uint32_t magic, generation;
  config_t display;
  uint32_t low, high;
  int32_t offset;
  int16_t slot;
  int8_t selected_trace, prior_marker;
  uint8_t dense, reserved_output, kind, count, sinc, thin, scale, tags;
  uint8_t smith, delta, track, minimum, interpolate, excluded_slots;
  union { properties_t normal; antenna_slot_t antenna; } grid;
  marker_set_t sets[3];
  fixture_bank_t fixtures;
  uint32_t reserved_step_ms, meter; /* Preserve offsets in older saved sessions. */
  uint32_t checksum;
} session_t;
_Static_assert(sizeof(session_t)<=8192-4,"internal session slot size");
_Static_assert(sizeof(session_t)<=sizeof lcd_buffer,"session transfer size");
#define SESSION_MAGIC 0x564e4105u

static uint32_t session_pack(session_t *p)
{
  memset(p,0,sizeof *p);
  p->magic=SESSION_MAGIC;
  p->fixtures=fixture_bank;
  /* Old step times were at most 1000. Preserve the calibration source
   * in the unused high byte without changing the session layout. */
  p->reserved_step_ms=(uint32_t)cal_source<<24;
  p->meter=lcr_hz | ((uint32_t)lcr_open()<<31);
  memcpy(p->sets,marker_sets,sizeof marker_sets);
  p->display=config;
  p->low=antenna_low; p->high=antenna_high;
  p->offset=frequency_offset; p->slot=lastsaveid;
  p->selected_trace=uistat.current_trace; p->prior_marker=previous_marker;
  p->dense=antenna_dense_count!=0;
  p->excluded_slots=excluded_auto_slots;
  p->kind=antenna_auto_kind; p->count=antenna_auto_count;
  p->sinc=antenna_sinc; p->thin=antenna_thin; p->scale=antenna_scale | (zero_modes<<1);
  p->tags=antenna_tags_hidden | (highlight_ham<<2) | (marker_table<<4); p->smith=smith_value_format | (instrument_mode<<4); p->delta=marker_delta;
  p->track=marker_tracking; p->minimum=search_minimum; p->interpolate=cal_auto_interpolate;
  marker_t *bank;
  if(p->dense){
    antenna_encode_slot(&p->grid.antenna);
    bank=p->grid.antenna.marker;
  }else{
    p->grid.normal=current_props;
    memcpy(p->grid.normal._cal_data,cal_data,sizeof p->grid.normal._cal_data);
    bank=p->grid.normal._markers;
  }
  /* Automatic marker positions are measurements. Recompute after restart. */
  for(int i=0;i<MARKER_COUNT;i++){
    if((auto_mask & (1u<<i)) || !bank[i].enabled) memset(&bank[i],0,sizeof bank[i]);
    else if(marker_tracking && !antenna_active() && i==active_marker){
      bank[i].index=0; bank[i].frequency=antenna_frequency(0);
    }
  }
  if(p->dense) p->grid.antenna.checksum=reference_checksum(&p->grid.antenna,offsetof(antenna_slot_t,checksum));
  return reference_checksum(p,offsetof(session_t,checksum));
}
static int session_read(int copy,session_t *p)
{
  /* v5 adds a frequency to each saved marker set. The grid size is unchanged. */
  static const uint16_t ends[]={offsetof(session_t,checksum),offsetof(session_t,checksum)-12,offsetof(session_t,reserved_step_ms)-12,offsetof(session_t,fixtures)-12,offsetof(session_t,sets)};
  for(unsigned i=0;;i++){
    if(i==5)return 0;
    unsigned end=ends[i];
    if(!reference_file(2,copy,p,end+4,0) || p->magic!=SESSION_MAGIC-i)continue;
    uint32_t sum;
    memcpy(&sum,(uint8_t *)p+end,4);
    if(sum!=reference_checksum(p,end))return 0;
    if(i){
      memset((uint8_t *)p+end,0,sizeof *p-end);
      if(!p->dense)migrate_markers(p->grid.normal._markers,7);
      /* Each old set held seven frequencies followed by four option bytes. */
      uint8_t *old=(uint8_t *)p->sets;
      const unsigned stride=sizeof(marker_set_t)-4;
      memmove(&p->fixtures,old+3*stride,sizeof p->fixtures+sizeof p->reserved_step_ms+sizeof p->meter);
      for(int j=2;j>=0;j--){
        memmove(&p->sets[j].kind,old+j*stride+7*4,4);
        memmove(p->sets[j].hz,old+j*stride,7*4);
        p->sets[j].hz[7]=0;
      }
    }
    break;
  }
  return
    (p->smith>>4)<=5 && p->display.light_theme<THEME_COUNT && p->count<=MARKER_COUNT &&
    p->selected_trace>=-1 && p->selected_trace<TRACES_MAX &&
    (p->dense || (p->grid.normal._sweep_points>=2 && p->grid.normal._sweep_points<=SWEEP_POINTS));
}
static int session_apply(const session_t *p)
{
  uint8_t old_mode=instrument_mode;
  /* Retired receiver (3) and sweep generator (5) reopen as stopped CW. */
  unsigned saved_mode=p->smith>>4;
  instrument_mode=saved_mode>MODE_VNA?MODE_CW:saved_mode;
  if(p->dense){
    if(!antenna_decode_slot(&p->grid.antenna)){ instrument_mode=old_mode; return 0; }
  }else{
    antenna_leave_dense();
    active_props=&current_props;
    current_props=p->grid.normal;
    update_frequencies();
    memcpy(markers,p->grid.normal._markers,sizeof current_props._markers);
  }
  memcpy(marker_sets,p->sets,sizeof marker_sets);
  fixture_bank=p->fixtures;
  unsigned source=p->reserved_step_ms>>24;
  cal_source=source<=CAL_SOURCE_MASTER?source:0;
  config=p->display;
  antenna_low=p->low; antenna_high=p->high; frequency_offset=p->offset;
  lastsaveid=p->slot; uistat.current_trace=p->selected_trace; previous_marker=p->prior_marker;
  /* Ignore the old output-enable byte, including in pre-14.34 records. */
  sweep_enabled=instrument_mode<MODE_CW;
  antenna_auto_kind=p->kind; antenna_auto_count=p->count;
  antenna_sinc=p->sinc; antenna_thin=p->thin; antenna_scale=p->scale&1; zero_modes=(p->scale>>1)&1; antenna_tags_hidden=p->tags&1;
  /* Ignore the old Smith rotation flag in bit 1. Older sessions stored the two highlight switches in bits 2 and 3. */
  highlight_ham=(p->tags & 0x0c)!=0;
  marker_table=(p->tags>>4)&1;
  smith_value_format=p->smith&15; marker_delta=p->delta; marker_tracking=p->track;
  search_minimum=p->minimum; cal_auto_interpolate=p->interpolate<=AUTO_CAL_MASTER?p->interpolate:AUTO_CAL_SLOTS;
  auto_mask=0;excluded_auto_slots=p->excluded_slots;
  return 1;
}
__attribute__((noipa)) void session_restore(void)
{
  session_t *p=(void *)lcd_buffer;
  session_restoring=1;
  int found=0;
  uint32_t meter=0;
  for(int copy=0;copy<2;copy++){
    if(session_read(copy,p) && (!found || (int32_t)(p->generation-session_generation)>0) &&
       session_apply(p)){session_generation=p->generation; meter=p->meter; found=1;}
  }
  /* Read only after the newest session is decoded. It shares lcd_buffer.
   * Never trust cached master terms after the user replaces/removes a file. */
  if(cal_source==CAL_SOURCE_MASTER){
    unsigned apply=cal_status&CALSTAT_APPLY;
    cal_source=0;
    cal_status=0;
    if(master_load() && !apply)cal_status&=~CALSTAT_APPLY;
  }
  lcr_restore(meter);
  swr_scale_restore();
  session_restoring=0;
  saved_signature=session_pack(p);
  session_ready=1;
}
static void session_save(int immediate,int force)
{
#ifndef NANOVNA_CAL_STORAGE_READONLY
  if(!session_ready) return;
  uint32_t now=HAL_GetTick();
  if(!force && (!immediate || session_io_error) && now-last_check<1500) return;
  last_check=now;
  session_t *p=(void *)lcd_buffer;
  uint32_t sig=session_pack(p);
  if(!force && sig==saved_signature && !session_io_error) return;
  uint32_t next=session_generation+1;
  p->generation=next;
  uint32_t sum=p->checksum=reference_checksum(p,offsetof(session_t,checksum));
  if(!reference_file(2,next&1,p,sizeof *p,1) || !session_read(next&1,p) ||
     p->checksum!=sum){session_io_error=1; return;}
  session_generation=next; saved_signature=sig; session_io_error=0;
#endif
}
void session_poll(int immediate)
{
#ifndef NANOVNA_CAL_STORAGE_READONLY
  if(immediate<0){
    last_check=HAL_GetTick();
    return;
  }
#endif
  session_save(immediate,0);
}
/* Each stored manual pin has a frequency in Hz. Zero reserves that slot for
 * automatic placement, subject to the exclusion mask. */
static int preset_number(const char *s,unsigned limit,unsigned *out)
{
  unsigned n=0;
  if(!*s)return 0;
  do{
    unsigned digit=(unsigned char)*s-'0';
    if(digit>9 || n>limit/10 || n*10+digit>limit)return 0;
    n=n*10+digit;
  }while(*++s);
  *out=n;
  return 1;
}
unsigned parse_hz(const char *s)
{
  unsigned hz;
  return preset_number(s,UINT32_MAX,&hz)?hz:UINT32_MAX;
}
void marker_set_usb(int argc,const char *argv[])
{
  unsigned slot;
  if(!argc || !preset_number(argv[0],3,&slot) || !slot)goto invalid;
  marker_set_t *s=&marker_sets[slot-1];
  if(argc==1){
    if(!s->valid){console_printf("EMPTY\r\n");return;}
    console_printf("MSET1 %u",s->kind|(s->count<<2)|(s->excluded<<6));
    for(unsigned i=0;i<MARKER_COUNT;i++)console_printf(" %u",(unsigned)s->hz[i]);
    console_printf("\r\n");
    return;
  }
#ifndef NANOVNA_CAL_STORAGE_READONLY
  unsigned flags;
  marker_set_t next={0};
  if(argc!=MARKER_COUNT+3 || strcmp(argv[argc-1],"!") ||
     !preset_number(argv[1],16383,&flags))goto invalid;
  next.kind=flags&3;
  next.count=(flags>>2)&15;
  next.excluded=flags>>6;
  next.valid=1;
  if(next.kind>AUTO_BOTH || next.count>MARKER_COUNT)goto invalid;
  for(unsigned i=0;i<MARKER_COUNT;i++){
    unsigned hz;
    if(!preset_number(argv[i+2],STOP_MAX,&hz) || (hz && hz<START_MIN))goto invalid;
    next.hz[i]=hz;
  }
  if(session_ready){
    marker_set_t old=*s;
    *s=next;
    /* Explicit imports must complete a verified write even during retry backoff. */
    session_save(1,1);
    if(!session_io_error){
      if(!old.valid)refresh_marker_set_button(slot-1);
      console_printf("OK\r\n");return;
    }
    *s=old;
  }
#endif
invalid:
  console_printf("ERR\r\n");
}
int session_clear(void)
{
  uint32_t invalid=0;
  session_ready=0;
  return reference_file(2,0,&invalid,sizeof invalid,1) &&
         reference_file(2,1,&invalid,sizeof invalid,1);
}

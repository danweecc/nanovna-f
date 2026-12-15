/* Port 1 series-equivalent meter. Never borrow the published trace, the
 * sweep coefficients or a reference slot for the local fixture calibration. */
static const menuitem_t lcr_cal_items[],lcr_scan_items[];
fixture_bank_t fixture_bank;
static float fixture[3][2];
uint8_t fixture_mask;
static const char *fixture_note;
static uint32_t lcr_last;
int lcr_running;
static struct {
  unsigned index, count, start, stop, prior_hz, crossing;
  float prior_im;
  int sign, done, pending;
} resonance;

int lcr_open(void)
{
  if(ui_mode!=UI_MENU)return 0;
  const menuitem_t *m=menu_stack[menu_current_level];
  return (m==guard_items && guard_fixture) || m==lcr_items || m==lcr_cal_items || m==lcr_scan_items;
}

static int fixture_slot(void)
{
  return lcr_hz==100000?0:lcr_hz==1000000?1:lcr_hz==10000000?2:-1;
}
static void fixture_recall(void)
{
  int slot=fixture_slot();
  fixture_mask=0;
  fixture_note=NULL;
  if(slot>=0 && (fixture_bank.valid&(1u<<slot))){
    memcpy(fixture,fixture_bank.osl[slot],sizeof fixture);
    fixture_mask=7;
  }
}
static void lcr_frequency(uint32_t hz)
{
  if(hz!=lcr_hz){lcr_hz=hz;fixture_recall();}
}
static void fixture_commit(int slot)
{
  if(slot<0)return;
  if(fixture_mask==7){
    memcpy(fixture_bank.osl[slot],fixture,sizeof fixture);
    fixture_bank.valid|=1u<<slot;
  }else{
    fixture_bank.valid&=~(1u<<slot);
    memset(fixture_bank.osl[slot],0,sizeof fixture);
  }
  session_poll(1);
}
static void lcr_action(int item)
{
  if(!item){antenna_input(KM_LCR-KM_ANT_START);return;}
  if(item==6){lcr_set_run(!lcr_running);return;}
  else lcr_frequency(item==1?100000:item==2?1000000:10000000);
  draw_menu();
}
static void lcr_capture(int item)
{
  int slot=fixture_slot();
  if(item==3){fixture_mask=0;fixture_note=NULL;fixture_commit(slot);}
  else if(!lcr_running)fixture_note="Run the meter first";
  else{
    int k=cal_order[item];
    int status=lcr_standard(k,lcr_hz,fixture[k]);
    if(status==CAL_CHECK_WARN){fixture_note=NULL;guard_prompt(item,1);return;}
    if(status==CAL_CAPTURE_OK){
      /* Start a fresh set only after the first accepted standard. */
      if(fixture_mask==7)fixture_mask=0;
      fixture_mask|=1u<<k;
      fixture_note=fixture_mask==7?NULL:"Captured. Fit the next standard.";
      if(fixture_mask==7)fixture_commit(slot);
    }else fixture_note=cal_error_message(status);
  }
  draw_menu();
}
static void guard_decide(int item)
{
  menu_current_level--;
  selection=0;
  cal_accept_once=item==1;
  if(guard_fixture)lcr_capture(guard_step);
  else menu_capture_standard(0);
  cal_accept_once=0;
}
static const menuitem_t guard_items[]={
 AC("RETRY",guard_decide),AC("\2ACCEPT\0ANYWAY",guard_decide),AB,AE};
static const menuitem_t lcr_cal_items[]={
 AC("OPEN",lcr_capture),AC("SHORT",lcr_capture),AC("50 " S_OHM,lcr_capture),
 AC("RESET",lcr_capture),AB,AE};
static void lcr_rescan(int item){(void)item;draw_menu();}
static const menuitem_t lcr_scan_items[]={AC("RESCAN",lcr_rescan),AB,AE};
static const menuitem_t lcr_items[]={
 AC("FREQUENCY",lcr_action),AC("100 kHz",lcr_action),AC("1 MHz",lcr_action),AC("10 MHz",lcr_action),
 AS("FIXTURE CAL",lcr_cal_items),AS("RESONANCE",lcr_scan_items),AC("PAUSE",lcr_action),AB,AE};

#define LCR_BG THEME_BACKGROUND
static void meter_text(const char *s,int x,int y,int size,uint16_t color)
{
  menu_text_at(s,x,y,color,LCR_BG,size);
}
static void meter_hz(unsigned hz,int y)
{
  char buf[20];
  snprintf(buf,sizeof buf,"%u",hz);
  group_readout(buf,sizeof buf);
  meter_text(buf,PLOT_RIGHT_OPEN-108-menu_width_at(buf,32),y,32,0x5dff);
  meter_text("Hz",PLOT_RIGHT_OPEN-96,y,32,0xb618);
}
static char meter_cache[5][28];
/* Keep the decimal and unit stationary. Each digit overwrites its own
 * opaque cell, so a changing reading never blanks the whole display. */
enum { LCR_DECIMALS = 1, LCR_PREFIX_OFFSET = LCR_DECIMALS + 2 };
static void meter_primary(const char *s,uint16_t color)
{
  const char *old=meter_cache[0], *dot=strchr(s,'.'), *prev=strchr(old,'.');
  int y=111,unit=PLOT_RIGHT_OPEN-96;
  if(!dot || !prev || *old!=*s){
    nt35510_fill(16,106,PLOT_RIGHT_OPEN-24,y+68-106,LCR_BG);
    if(!dot){meter_text(s,20,y+12,40,color);return;}
    meter_text(*s=='I'?"Inductance":*s=='C'?"Capacitance":"Resistance",20,128,32,color);
    prev=NULL;
  }
  if(!prev || strcmp(dot+LCR_PREFIX_OFFSET,prev+LCR_PREFIX_OFFSET)){
    nt35510_fill(unit,y+26,92,44,LCR_BG);
    const char *suffix=dot+LCR_PREFIX_OFFSET+(dot[LCR_PREFIX_OFFSET]==' ');
    int size=menu_width_at(suffix,42)>92?36:42;
    meter_text(suffix,unit,y+58-3*size/4,size,color);
  }
  int dx=unit-12-LCR_DECIMALS*46-24;
  for(int i=-3;i<=LCR_DECIMALS;i++){
    char c=dot[i];
    if(prev && c==prev[i])continue;
    int x=i<=0?dx+i*46:dx+24+(i-1)*46;
    if(c==' ')nt35510_fill(x,y,46,64,LCR_BG);
    else meter_digit(c,x,y,color,LCR_BG);
  }
}
static int meter_row(int row){return (200)+(row-1)*55;}
static void meter_line(unsigned row,const char *s,uint16_t color)
{
  if(!strcmp(meter_cache[row],s))return;
  if(!row)meter_primary(s,color);
  else{
    int y=meter_row(row),right=PLOT_RIGHT_OPEN-108;
    if(row<4){
      char text[32];
      snprintf(text,sizeof text,"%s",s);
      /* Group thousands without isolating the last fractional digit. */
      char *point=strchr(text,'.');
      if(point){
        *point=0;
        group_readout(text,sizeof text);
        strcpy(text+strlen(text),s+(point-text));
      }
      int size=40;
      int x=right-menu_width_at(text,size);
      nt35510_fill(176,y,x-176,size,LCR_BG);
      meter_text(text,x,y,size,color);
    }else{
      nt35510_fill(180,y,PLOT_RIGHT_OPEN-192,32,LCR_BG);
      meter_text(s,PLOT_RIGHT_OPEN-20-menu_width_at(s,32),y,32,color);
    }
  }
  snprintf(meter_cache[row],sizeof meter_cache[row],"%s",s);
}
static void lcr_draw(void)
{
  const menuitem_t *menu=menu_stack[menu_current_level];
  mode_output();
  lcr_last=HAL_GetTick()-200;
  memset(meter_cache,0,sizeof meter_cache);
  nt35510_fill(0,0,PLOT_RIGHT_OPEN,PANEL_HEIGHT,LCR_BG);
  meter_text(menu==lcr_items?"LCR Meter":menu==lcr_cal_items?"Fixture calibration":"Resonance scan",20,9,36,0xffff);
  meter_text("PORT 1",PLOT_RIGHT_OPEN-110,14,28,0xfe8a);
  nt35510_fill(20,57,PLOT_RIGHT_OPEN-40,1,0x5b0d);
  if(menu==lcr_scan_items){
    memset(&resonance,0,sizeof resonance);
    resonance.count=antenna_points();
    resonance.start=antenna_frequency(0);
    resonance.stop=antenna_frequency(resonance.count-1);
    meter_text("Start",20,80,26,0xb618);meter_hz(resonance.start,80);
    meter_text("Stop",20,122,26,0xb618);meter_hz(resonance.stop,122);
    meter_text(cal_status&CALSTAT_APPLY?"Sweep correction":"Uncalibrated sweep",20,178,24,0xfe8a);
    meter_text("Uses the chart range and point count.",20,384,22,0xb618);
    meter_text("Single-frequency fixture cal is excluded.",20,416,22,0xb618);
    if(!lcr_running)meter_text("Run the meter first",20,245,28,0xfca0);
    return;
  }
  meter_text("Frequency",20,66,32,0xb618);meter_hz(lcr_hz,66);
  if(menu==lcr_cal_items){
    meter_text("Fit each standard, then tap its button.",20,129,23,0xffff);
    const char *steps[]={"Open fixture","Short across terminals","50 " S_OHM " load"};
    for(int i=0;i<3;i++){
      int yes=fixture_mask&(1u<<cal_order[i]);
      meter_text(steps[i],20,187+45*i,24,0xb618);
      meter_text(yes?"Done":"Pending",PLOT_RIGHT_OPEN-120,187+45*i,24,yes?0x67d2:0xfe8a);
    }
    int preset=fixture_slot()>=0;
#ifdef NANOVNA_CAL_STORAGE_READONLY
    preset=0;
#endif
    const char *note=fixture_note?fixture_note:fixture_mask==7?
      (preset && !session_io_error?"Saved. Connect the component.":"Ready. Session only."):NULL;
    if(note)meter_text(note,20,348,24,0x5dff);
    meter_text(!preset?"Temporary calibration only.":session_io_error?"Save failed. Check storage.":
      "RESET clears this frequency only.",20,415,22,0xb618);
    return;
  }
  nt35510_fill(20,meter_row(1)-12,PLOT_RIGHT_OPEN-40,1,0x5b0d);
  for(int i=1;i<=3;i++){
    int y=meter_row(i)+(5);
    meter_text(i==1?"Resistance":i==2?"Reactance":"Q factor",20,y,32,0xb618);
    if(i<3)meter_text(S_OHM,PLOT_RIGHT_OPEN-96,y,32,0xb618);
  }
  meter_text("Correction",20,meter_row(4),32,0xb618);
  nt35510_fill(20,meter_row(4)+49,PLOT_RIGHT_OPEN-40,1,0x5b0d);
  meter_text("Series equivalent  /  Unpowered parts only",20,meter_row(4)+65,28,0xb618);
  if(!lcr_running)meter_text("PAUSED",PLOT_RIGHT_OPEN-235,14,28,0xf986);
}

/* Holding a reading must not change the chart or arm a stopped generator. */
void lcr_set_run(int run)
{
  lcr_running=run;
  if(menu_stack[menu_current_level]!=lcr_items){draw_menu();return;}
  mode_output();
  draw_menu_button(lcr_items,6);
  nt35510_fill(PLOT_RIGHT_OPEN-235,14,122,30,LCR_BG);
  if(!run)meter_text("PAUSED",PLOT_RIGHT_OPEN-235,14,28,0xf986);
  lcr_last=HAL_GetTick()-200;
}

/* The reactive component follows X = wL or X = -1/(wC). When X is near
 * zero report resistance instead of amplifying noise into a huge C. */
void lcr_readout(float r,float x,unsigned hz,char *out)
{
  if(!isfinite(r) || !isfinite(x)){strcpy(out,"Open or invalid");return;}
  if(r< -1 && fabsf(x)<.05f){strcpy(out,"Check fixture or cal");return;}
  float w=6.28318530718f*hz;
  int resistive=fabsf(x)<.05f;
  float v=resistive?r:x>0?x/w:-1/(x*w);
  const char *label=resistive?"Resistance":x>0?"Inductance":"Capacitance";
  const char *units=resistive?S_OHM:x>0?"H":"F";
  const char *prefix=resistive?" kMG":" munpf";
  /* Keep the larger unit down to 0.98 to prevent range chatter. */
  const char *last=strchr(meter_cache[0],'.');
  char prior=last && *meter_cache[0]==*label?last[LCR_PREFIX_OFFSET]:0;
  if(resistive){
    while(prefix[1] && (v>=999.95f || (v>=980 && prefix[1]==prior))){
      v/=1000;prefix++;
    }
  }else{
    while(prefix[1] && v<(*prefix==prior?.98f:.99995f)){v*=1000;prefix++;}
  }
  if(!isfinite(v) || v>=999.95f){strcpy(out,"Out of range");return;}
  snprintf(out,28,"%s   %.*f %c%s",label,LCR_DECIMALS,v,*prefix,units);
}
static void lcr_scan_point(void)
{
  if(resonance.done)return;
  unsigned n=antenna_points(),i=resonance.index;
  if(n!=resonance.count || antenna_frequency(0)!=resonance.start ||
     antenna_frequency(n-1)!=resonance.stop){lcr_draw();return;}
  uint32_t hz=antenna_frequency(i);
  float z[2];
  lcr_sample(hz,z);
  lcr_correct(hz,z,NULL);
  /* Bracket a change in reactance sign outside a noise band. */
  float im=z[1];
  if(!isfinite(im) || !isfinite(z[0])){
    resonance.sign=resonance.pending=0;
    resonance.crossing=0;
  }
  else if(fabsf(im)>0.01f){
    int sign=im>0?1:-1;
    /* A single reversed reading is not evidence of resonance. */
    if(sign==resonance.sign){
      resonance.pending=0;resonance.crossing=0;
    }else if(sign==resonance.pending){
      if(resonance.sign)resonance.done=1;
      resonance.sign=sign;resonance.pending=0;
    }else{
      resonance.pending=sign;
      if(resonance.sign)resonance.crossing=resonance.prior_hz+(unsigned)((hz-resonance.prior_hz)*
          (double)resonance.prior_im/(resonance.prior_im-im)+0.5);
    }
    if(sign==resonance.sign){resonance.prior_hz=hz;resonance.prior_im=im;}
  }
  if(++resonance.index==n && !resonance.done){
    resonance.crossing=0;resonance.done=1;
  }
  int width=PLOT_RIGHT_OPEN-40;
  nt35510_fill(20,222,width*resonance.index/n,4,0x5dff);
  if(resonance.done){
    if(resonance.crossing){
      meter_text("Estimate at first crossing",20,244,32,0x67d2);
      bold_mhz(resonance.crossing,PLOT_RIGHT_OPEN-20,292,0x5dff);
    }else meter_text("No crossing found",20,252,26,0xfe8a);
  }
}
void lcr_poll(void)
{
  const menuitem_t *menu=menu_stack[menu_current_level];
  if(!lcr_running || menu==guard_items || menu==lcr_cal_items){osDelay(5);return;}
  if(menu==lcr_scan_items){
    if(resonance.done)osDelay(5);else lcr_scan_point();
    return;
  }
  uint32_t now=HAL_GetTick();
  if(now-lcr_last<200){osDelay(5);return;}
  lcr_last=now;
  float z[2]={0};
  for(int i=0;i<4;i++){
    float s[2];lcr_sample(lcr_hz,s);
    z[0]+=s[0]*.25f;z[1]+=s[1]*.25f;
  }
  int correction=lcr_correct(lcr_hz,z,fixture_mask==7?fixture:NULL);
  float r,x;
  reflection_impedance(z,&r,&x);
  char value[28];
  lcr_readout(r,x,lcr_hz,value);
  meter_line(0,value,0x5dff);
  for(int i=1;i<=3;i++){
    float v=i==1?r:i==2?x:r>0?fabsf(x)/r:NAN;
    if(!isfinite(v) || !isfinite(r))strcpy(value,"---");
    else snprintf(value,sizeof value,fabsf(v)<1000000?"%.1f":"%.1e",v);
    meter_line(i,value,0xffff);
  }
  int full=(cal_status & (CALSTAT_ED|CALSTAT_ES|CALSTAT_ER))==(CALSTAT_ED|CALSTAT_ES|CALSTAT_ER);
  const char *status=correction==2?"Fixture OSL":correction?(full?"Sweep calibration":"Partial sweep cal"):"Not calibrated";
  meter_line(4,status,correction==2 || (correction && full)?0x67d2:0xfe8a);
}
#undef LCR_BG

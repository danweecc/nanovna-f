/* Antenna mode reuses the device's touch, lever and numeric keypad paths. */
static int ref_slot, marker_edit_slot;
static int ref_capture_ready,ref_save_failed;
static const uint8_t ref_menu_action[]={REF_CAPTURE,REF_SAVE,REF_TOGGLE,REF_COLOUR,REF_DELETE};
static int tapped_band = -1;
static const menuitem_t antenna_axis_items[];
static struct { uint32_t lo,hi; unsigned points; } draft;
static char setup_error[48];
static const menuitem_t antenna_sweep_items[], antenna_marker_items[], antenna_ref_actions[];
static const menuitem_t antenna_manual_items[], antenna_draft_bands[];
static const menuitem_t antenna_count_items[];

/* A committed setting keeps the current menu and its original Back path. */
static void refresh_setting(void)
{
  antenna_invalidate();
  if(ui_mode==UI_MENU)draw_menu();
}
static void init_sweep_draft(void)
{
  draft.lo=antenna_frequency(0);draft.hi=antenna_frequency(antenna_points()-1);draft.points=antenna_points();
  setup_error[0]=0;
}
static void open_sweep(int item)
{
  (void)item;
  init_sweep_draft();
  menu_push_submenu(antenna_sweep_items);
}
static void antenna_input(int item)
{
  ui_mode_keypad(KM_ANT_START+item);
  selection=0;
  ui_process_keypad();
}
#ifdef NANOVNA_HW32
static const char *clock_status;
static void clock_action(int item)
{
  if(menu_stack[menu_current_level]!=clock_items){
    clock_status=clock32_read(&clock_edit)?"Local time":"Clock unset";
    menu_push_submenu(clock_items);
  }else if(item<2){
    antenna_input(KM_DATE-KM_ANT_START+item);
  }else{
    clock_status=clock32_set(clock_edit.date,clock_edit.time)?"Clock set":"Clock not set";
    draw_menu();
  }
}
#endif
static int commit_grid(void)
{
  if(draft.hi>mode_frequency_limit() || draft.points>mode_point_limit()){
    init_sweep_draft();
    snprintf(setup_error,sizeof setup_error,"Maximum %u MHz, %u points",mode_frequency_limit()/1000000,mode_point_limit());
    return 0;
  }
  if (draft.lo==antenna_frequency(0) && draft.hi==antenna_frequency(antenna_points()-1) &&
      draft.points==antenna_points()) return 1;
  if (antenna_set_grid(draft.lo,draft.hi,draft.points)){
    request_to_redraw_grid();
    return 1;
  }
  init_sweep_draft();
  snprintf(setup_error,sizeof setup_error,"Range too narrow for point count");
  return 0;
}
static void max_range(int item)
{
  (void)item;
  draft.lo=START_MIN;
  draft.hi=mode_frequency_limit();
  setup_error[0]=0;
  commit_grid();
  draw_menu();
}
static void set_draft_band(int item)
{
  if(item==6){draft.lo=1000000;draft.hi=30000000;}
  else {draft.lo=sweep_bands[item].lo;draft.hi=sweep_bands[item].hi;}
  setup_error[0]=0;
}
static void draft_band(int item)
{
  set_draft_band(item);
  commit_grid();
  draw_menu();
}
uint32_t lcr_hz=1000000;
static void lcr_frequency(uint32_t hz);
static int commit_value(unsigned mode,double value)
{
  if(mode==KM_ANT_LOW || mode==KM_ANT_HIGH){
    if(!(value>=1 && value<=99.9))return 0;
    unsigned limit=(unsigned)(value*10+0.5);
    if(mode==KM_ANT_LOW){
      if(limit>=antenna_high)return 0;
      antenna_low=limit;
    } else {
      if(limit<=antenna_low)return 0;
      antenna_high=limit;
    }
    antenna_scale=1;
#ifndef NANOVNA_CAL_STORAGE_READONLY
    if(config_save()!=0)menu_storage_error("SWR scale save failed");
#endif
    antenna_invalidate();
    return 1;
  }
  if(!(value>=0 && value<=STOP_MAX)) return 0;
  uint32_t v=(uint32_t)(value+0.5);
#ifdef NANOVNA_HW32
  if(mode==KM_DATE || mode==KM_TIME){
    if(value!=v || !clock32_valid(mode==KM_DATE?v:20000101,mode==KM_TIME?v:0))return 0;
    if(mode==KM_DATE)clock_edit.date=v;
    else clock_edit.time=v;
    clock_status="Press SET CLOCK";
    return 1;
  }
#endif
  if(mode==KM_LCR){if(v<START_MIN || v>LCR_MAX)return 0;lcr_frequency(v);return 1;}
  if(mode==KM_ANT_MARKER)return antenna_fix_marker(marker_edit_slot,v);
  unsigned span=draft.hi-draft.lo;
  unsigned center=draft.lo+span/2;
  switch(mode){
  case KM_ANT_START:
    if(v<START_MIN || v>STOP_MAX)return 0;
    draft.lo=v;if(instrument_mode==MODE_CW || draft.hi<v)draft.hi=v;break;
  case KM_ANT_STOP:
    if(v<START_MIN || v>STOP_MAX)return 0;
    draft.hi=v;if(draft.lo>v)draft.lo=v;break;
  case KM_ANT_CENTER:
    if(v<START_MIN+span/2 || v>STOP_MAX-(span-span/2))return 0;
    draft.lo=v-span/2;draft.hi=draft.lo+span;break;
  case KM_ANT_SPAN:
    if(center<START_MIN+v/2 || center>STOP_MAX-(v-v/2))return 0;
    draft.lo=center-v/2;draft.hi=draft.lo+v;break;
  case KM_ANT_POINTS:
    if(v<2 || v>mode_point_limit() || value!=v)return 0;
    draft.points=v;break;
  case KM_ANT_STEP:
    if(!v || v>span)return 0;
    /* Keep only whole intervals. One of the points is the start itself. */
    unsigned intervals=span/v;
    if(intervals>=mode_point_limit()) intervals=mode_point_limit()-1;
    draft.points=intervals+1;
    draft.hi=draft.lo+intervals*v;
    break;
  default:return 0;
  }
  return commit_grid();
}
static const menuitem_t marker_edit_items[];
static void edit_pin(int item)
{
  if(item){
    antenna_unpin(marker_edit_slot);
    menu_move_back();
  }else antenna_input(KM_ANT_MARKER-KM_ANT_START);
}
static void select_manual(int item)
{
  if(antenna_marker_is_auto(item)){
    antenna_manual(item);
    if(antenna_auto_count)antenna_auto_count--;
    previous_marker=active_marker;active_marker=item;
    refresh_setting();
    return;
  }
  marker_edit_slot=item;
  if(antenna_marker_bank()[item].enabled){
    active_marker=item;
    menu_push_submenu(marker_edit_items);
  }else edit_pin(0);
}
static void panel_text(int y,const char *msg,int color);
static void find_extremum(int item)
{
  if (antenna_find_marker(item%2 ? 1 : -1,item<2 ? AUTO_DIPS : AUTO_PEAKS))
    refresh_setting();
  else {
    nt35510_fill(0,416,PLOT_RIGHT_OPEN,48,THEME_BACKGROUND);
    panel_text(420,item<2 ? "No dip in this direction" : "No peak in this direction",0xb618);
  }
}
static void clear_markers(int item)
{
  (void)item;
  antenna_auto_count=0;
  for(int m=0;m<MARKER_COUNT;m++){
    antenna_manual(m);
    antenna_marker_bank()[m].enabled=0;
  }
  active_marker=previous_marker=-1;
  refresh_setting();
}
static void remove_slot(int item)
{
  if(!antenna_marker_bank()[item].enabled)return;
  antenna_remove_marker(item);
  ensure_selection();
  draw_menu();
}
static void change_marker_type(int item)
{
  (void)item;
  int m=active_marker;
  if(m<0)return;
  if(antenna_marker_is_auto(m)){
    select_manual(m);
  }else{
    antenna_unpin(m);
    refresh_setting();
  }
}
static void auto_kind(int item)
{
  antenna_allow_auto_slots();
  antenna_auto_kind=item;
  if(!antenna_auto_count) antenna_auto_count=1;
  antenna_auto();refresh_setting();
}
static void auto_count(int item)
{
  antenna_allow_auto_slots();
  antenna_auto_count=item;
  antenna_auto();refresh_setting();
}
static void open_reference(int item)
{
  ref_slot=item;
  ref_save_failed=0;
  menu_push_submenu(antenna_ref_actions);
}
static void ref_action(int item)
{
  int action=ref_menu_action[item];
  if(!antenna_ref_action_ready(ref_slot,action))return;
  ref_save_failed=!antenna_reference(ref_slot,action) && action==REF_SAVE;
  draw_menu();
}
enum { LINE_WIDTH_FIRST=2 };
static const menuitem_t antenna_line_items[];
static void set_line_option(int item)
{
  int first=item<LINE_WIDTH_FIRST ? 0 : LINE_WIDTH_FIRST;
  if (first==0) antenna_sinc=item;
  else antenna_thin=item-first;
  antenna_invalidate();
  draw_menu_button(antenna_line_items,first);
  draw_menu_button(antenna_line_items,first+1);
}
static const uint8_t scales[]={0,2,4,5,10,20};
static void swr_scale(int item)
{
  antenna_scale=item!=0;
  if(item){antenna_low=10;antenna_high=scales[item]*10;}
#ifndef NANOVNA_CAL_STORAGE_READONLY
  if(config_save()!=0)menu_storage_error("SWR scale save failed");
#endif
  refresh_setting();
}
static void open_axis(int item)
{
  (void)item;
  setup_error[0]=0;menu_push_submenu(antenna_axis_items);
}
static void axis_entry(int item){antenna_input(KM_ANT_LOW-KM_ANT_START+item);}
#define AC(s,f) {MT_CALLBACK,s,f}
#define AS(s,m) {MT_SUBMENU,s,m}
#define AB {MT_CANCEL,S_LARROW" BACK",NULL}
#define AE {MT_NONE,NULL,NULL}
#include "lcr.inc"
static const menuitem_t antenna_range_items[]={
 AC("START",antenna_input),AC("STOP",antenna_input),AC("CENTRE",antenna_input),AC("SPAN",antenna_input),AC("MAX RANGE",max_range),AS("BANDS",antenna_draft_bands),AB,AE};
static void density_input(int item){antenna_input(item+4);}
static const menuitem_t antenna_density_items[]={
 AC("POINTS",density_input),AC("STEP",density_input),AB,AE};
static const menuitem_t antenna_draft_bands[]={
 AC("80 m",draft_band),AC("40 m",draft_band),AC("20 m",draft_band),AC("10 m",draft_band),
 AC("2 m",draft_band),AC("70 cm",draft_band),AC("HF 1-30MHz",draft_band),AB,AE};
static void save_trace_button(int item)
{
  (void)item;
  nt35510_fill(0,375,PLOT_RIGHT_OPEN,34,THEME_BACKGROUND);
  panel_text(375,"Saving trace...",0xfe8a);
  snprintf(setup_error,sizeof setup_error,"%s",trace_save());
  draw_menu();
}
static unsigned file_page,file_slot;
static int file_count;
static const menuitem_t file_items[];
static void move_sample(int item)
{
  view_selected=1;
  if(item==0 && view_cursor)view_cursor--;
  if(item==1 && view_cursor+1<saved_view.count)view_cursor++;
  draw_menu();
}
static const menuitem_t view_items[]={
 AC("PREV PT",move_sample),AC("NEXT PT",move_sample),AB,AE};
static void browse_files(int item)
{
  if(item==TRACE_PAGE)file_page--;
  else if(item==TRACE_PAGE+1)file_page++;
  else file_page=0;
  file_count=trace_page(file_page*TRACE_PAGE);
  setup_error[0]=0;
  if(menu_stack[menu_current_level]==file_items){ensure_selection();draw_menu();}
  else menu_push_submenu(file_items);
}
static void view_file(int item)
{
  file_slot=item;
  if(trace_load(trace_names[item])){
    setup_error[0]=0;
    menu_push_submenu(view_items);
  }else{
    strcpy(setup_error,"Cannot read this trace.");
    draw_menu();
  }
}
static const menuitem_t file_items[]={
 AC(trace_names[0],view_file),AC(trace_names[1],view_file),AC(trace_names[2],view_file),
 AC(trace_names[3],view_file),AC(trace_names[4],view_file),
 AC("PREV PAGE",browse_files),AC("NEXT PAGE",browse_files),AB,AE};
static const menuitem_t antenna_sweep_items[]={
 AS("RANGE",antenna_range_items),AS("SAMPLING",antenna_density_items),
 AS("MARKERS",antenna_marker_items),AC("SAVE TRACE",save_trace_button),AC("LOAD TRACE",browse_files),AB,AE};
static const menuitem_t marker_edit_items[]={
 AC("FREQUENCY",edit_pin),AC("AUTO",edit_pin),AB,AE};
static const menuitem_t antenna_manual_items[]={
 AC("M1",select_manual),AC("M2",select_manual),AC("M3",select_manual),AC("M4",select_manual),
 AC("M5",select_manual),AC("M6",select_manual),AC("M7",select_manual),AC("M8",select_manual),AB,AE};
static const menuitem_t antenna_remove_items[]={
 AC("M1",remove_slot),AC("M2",remove_slot),AC("M3",remove_slot),AC("M4",remove_slot),
 AC("M5",remove_slot),AC("M6",remove_slot),AC("M7",remove_slot),AC("M8",remove_slot),AB,AE};
static const menuitem_t antenna_count_items[]={
 AC("OFF",auto_count),AC("1",auto_count),AC("2",auto_count),AC("3",auto_count),
 AC("4",auto_count),AC("5",auto_count),AC("6",auto_count),AC("7",auto_count),AC("8",auto_count),AB,AE};
static const menuitem_t antenna_kind_items[]={
 AC("DIPS",auto_kind),AC("PEAKS",auto_kind),AC("BOTH",auto_kind),
 AC("SELECT M",change_marker_type),AB,AE};
static const menuitem_t antenna_find_items[]={
 AC("PREV DIP",find_extremum),AC("NEXT DIP",find_extremum),
 AC("PREV PEAK",find_extremum),AC("NEXT PEAK",find_extremum),AB,AE};
static void use_marker_set(int item)
{
  marker_set_action(item);
  if(item<3)antenna_auto();
  refresh_setting();
  panel_text(405,item<3?"Set loaded":session_io_error?"Save failed":"Set saved",0xfe8a);
}
static const menuitem_t marker_sets_items[]={
 AC("LOAD 1",use_marker_set),AC("LOAD 2",use_marker_set),AC("LOAD 3",use_marker_set),
 AC("SAVE 1",use_marker_set),AC("SAVE 2",use_marker_set),AC("SAVE 3",use_marker_set),AB,AE};
/* mset runs under the same mutex as the front panel. */
void refresh_marker_set_button(int slot)
{
  if(ui_mode==UI_MENU && menu_stack[menu_current_level]==marker_sets_items)
    draw_menu_button(marker_sets_items,slot);
}
static const menuitem_t antenna_marker_items[]={
 AS("MANUAL",antenna_manual_items),AS("TYPE",antenna_kind_items),AS("AUTO COUNT",antenna_count_items),
 AS("FIND",antenna_find_items),
 AS("DELETE",antenna_remove_items),AC("ALL OFF",clear_markers),AS("SETS",marker_sets_items),AB,AE};
static const menuitem_t antenna_ref_actions[]={
 AC("CAPTURE",ref_action),AC("SAVE",ref_action),AC("SHOW/HIDE",ref_action),AC("COLOUR",ref_action),AC("DELETE",ref_action),AB,AE};
static const menuitem_t antenna_ref_items[]={AC("REF A",open_reference),AC("REF B",open_reference),AB,AE};
static const menuitem_t antenna_line_items[]={
 AC("LINEAR",set_line_option),AC("SINC",set_line_option),
 AC("2 PIXELS",set_line_option),AC("1 PIXEL",set_line_option),AB,AE};
static const menuitem_t antenna_axis_items[]={
 AC("LOWER",axis_entry),AC("UPPER",axis_entry),AB,AE};
static const menuitem_t antenna_scale_items[]={
 AC("AUTO",swr_scale),AC("1 - 2",swr_scale),AC("1 - 4",swr_scale),AC("1 - 5",swr_scale),AC("1 - 10",swr_scale),AC("1 - 20",swr_scale),AC("CUSTOM",open_axis),AB,AE};
static void toggle_table(int item)
{
  (void)item;
  marker_table=!marker_table;
  refresh_setting();
}
static void toggle_ham(int item)
{
  (void)item;
  highlight_ham=!highlight_ham;
  refresh_setting();
}
static const menuitem_t antenna_style_items[]={
 AS("LINE TYPE",antenna_line_items),AS("SWR SCALE",antenna_scale_items),AS("THEME",theme_items),AC("HAM BANDS",toggle_ham),AC("MARKER INFO",toggle_table),AB,AE};
static const menuitem_t antenna_top[]={
 AS("MODE",menu_display),AC("SWEEP",open_sweep),AS("REFERENCE",antenna_ref_items),
 AS("STYLE",antenna_style_items),
 AS("SYSTEM",menu_system),{MT_CLOSE,"CLOSE",NULL},AE};
static void set_vna_view(int item)
{
  set_trace_type(uistat.current_trace,item?TRC_PHASE:TRC_LOGMAG);
  antenna_grid_changed();refresh_setting();
}
static void baseline_action(int item)
{
  if(item==0)ref_save_failed=!mode_ref_save();
  else mode_ref_toggle();
  draw_menu();
}
static const menuitem_t baseline_items[]={
 AC("SAVE TRACE",baseline_action),AC("ZERO",baseline_action),AB,AE};
static const menuitem_t vna_view_items[]={AC("LOG MAG",set_vna_view),AC("PHASE",set_vna_view),AB,AE};
static const menuitem_t chart_style_items[]={AS("LINE TYPE",antenna_line_items),AS("THEME",theme_items),AC("HAM BANDS",toggle_ham),AC("MARKER INFO",toggle_table),AB,AE};
static const menuitem_t smith_style_items[]={
 AS("LINE TYPE",antenna_line_items),AS("THEME",theme_items),
 AC("TOUCH TEST",menu_touchtest_cb),AC("MARKER INFO",toggle_table),AB,AE};
static const menuitem_t smith_top[]={AS("MODE",menu_display),AC("SWEEP",open_sweep),AS("STYLE",smith_style_items),
 AS("CAL",menu_cal),{MT_CLOSE,"CLOSE",NULL},AE};
static const menuitem_t vna_top[]={AS("MODE",menu_display),AC("SWEEP",open_sweep),AS("VIEW",vna_view_items),
 AS("REFERENCE",baseline_items),AS("STYLE",chart_style_items),AS("CAL",menu_cal),{MT_CLOSE,"CLOSE",NULL},AE};
static void generator_frequency(int item){(void)item;init_sweep_draft();antenna_input(0);}
static void generator_output(int item)
{
  toggle_sweep();
  draw_menu_button(menu_stack[menu_current_level],item);
}
static const menuitem_t cw_top[]={AS("MODE",menu_display),AC("FREQUENCY",generator_frequency),AC("OUTPUT",generator_output),AB,AE};
static const menuitem_t *mode_menu(void)
{
  static const menuitem_t *const menus[]={antenna_top,smith_top,vna_top,NULL,cw_top};
  return antenna_active()?menus[instrument_mode]:menu_top;
}
#undef AC
#undef AS
#undef AB
#undef AE

static int draft_panel(void)
{
  const menuitem_t *m=menu_stack[menu_current_level];
  return m==antenna_sweep_items || m==antenna_density_items || m==antenna_range_items || m==antenna_draft_bands;
}
static int marker_panel(const menuitem_t *menu)
{
  return menu==marker_edit_items || menu==marker_sets_items || menu==antenna_marker_items || menu==antenna_manual_items || menu==antenna_remove_items ||
         menu==antenna_find_items || menu==antenna_kind_items || menu==antenna_count_items;
}
int antenna_panel_open(void)
{
  if(lcr_open())return 1;
  if(ui_mode!=UI_MENU || !antenna_active())return 0;
  const menuitem_t *m=menu_stack[menu_current_level];
#ifdef NANOVNA_HW32
  if(m==clock_items)return 1;
#endif
  return m==file_items || m==view_items || m==version_items || m==baseline_items || m==antenna_axis_items || draft_panel() || marker_panel(m) || m==antenna_ref_actions;
}
static void panel_text(int y,const char *msg,int color)
{
  int right=ui_mode==UI_KEYPAD ? EDITOR_LEFT : PLOT_RIGHT_OPEN;
  if(menu_text_width(msg)<=right-24) menu_text(msg,20,y,color,THEME_BACKGROUND);
  else nt35510_drawstring(&font_10x20,msg,20,y,color,THEME_BACKGROUND);
}
static void number_at(int right,int y,const char *value,uint16_t color)
{
  /* All numeric characters, including punctuation, occupy a Roboto digit cell. */
  int cell=menu_text_width("0");
  char grouped[24];
  snprintf(grouped,sizeof grouped,"%s",value);
  group_readout(grouped,sizeof grouped);
  value=grouped;
  int x=right;
  for(const char *p=value;*p;p++)x-=*p==' '?cell/3:cell;
  for(;*value;value++){
    if(*value==' '){x+=cell/3;continue;}
    char glyph[]={*value,0};
    menu_text(glyph,x+(cell-menu_text_width(glyph))/2,y,color,THEME_BACKGROUND);
    x+=cell;
  }
}
static void setting_row(int y,const char *label,const char *value,const char *unit,uint16_t color)
{
  int right=PLOT_RIGHT_OPEN/2+40;
  panel_text(y,label,color);
  number_at(right,y,value,color);
  menu_text(unit,right+10,y,color,THEME_BACKGROUND);
}
static void uint_row(int y,const char *label,unsigned value,const char *unit,uint16_t color)
{
  char text[12];
  snprintf(text,sizeof text,"%u",value);
  setting_row(y,label,text,unit,color);
}
static void reference_detail(int y,const char *label,unsigned value,const char *unit,int captured)
{
  int right=PLOT_RIGHT_OPEN/2+40;
  panel_text(y,label,0xd69a);
  char text[12]="---";
  if(captured)snprintf(text,sizeof text,"%u",value);
  number_at(right,y,text,captured?0x5dff:0xb618);
  if(captured)menu_text(unit,right+10,y,0xd69a,THEME_BACKGROUND);
}
static void sampling_rows(unsigned count,int valid)
{
  uint32_t span=draft.hi-draft.lo;
  uint_row(236,"Points",count,"",0xffff);
  uint_row(269,"Step",(span+count-2)/(count-1),"Hz",0xffff);
  uint_row(310,valid?"Est. acquisition":"Current acq. est.",antenna_estimate(count),"ms",0xfe8a);
}
static void marker_column(const char *text, int center, int y, uint16_t color)
{
  menu_text(text,center-menu_text_width(text)/2,y,color,THEME_BACKGROUND);
}
#define MARKER_ID_X (PLOT_RIGHT_OPEN/12)
#define MARKER_TYPE_X (PLOT_RIGHT_OPEN*3/10)
#define MARKER_FREQ_X (PLOT_RIGHT_OPEN*5/8)
#define MARKER_SWR_X (PLOT_RIGHT_OPEN*9/10)
static void draw_marker_rows(int force)
{
  static struct { unsigned hz; const char *type; char swr[12]; uint8_t enabled, selected; } last[MARKER_COUNT];
  const menuitem_t *menu=menu_stack[menu_current_level];
  if(ui_mode!=UI_MENU || !marker_panel(menu))return;
  static int find_locked;
  if(menu==antenna_marker_items || menu==antenna_kind_items){
    int locked=active_marker<0 ? -1 : 2*active_marker+antenna_marker_is_auto(active_marker);
    if(!force && locked!=find_locked)draw_menu_button(menu,3);
    find_locked=locked;
  }
  unsigned pending=antenna_pending_markers();
  for(int m=0;m<MARKER_COUNT;m++){
    int searching=pending & (1u<<m);
    int enabled=antenna_marker_bank()[m].enabled, selected=m==active_marker && enabled;
    unsigned hz=enabled?antenna_marker_bank()[m].frequency:0;
    const char *type=searching ? (antenna_auto_kind==AUTO_DIPS?"Auto dip":
      antenna_auto_kind==AUTO_PEAKS?"Auto peak":"Auto both") : antenna_marker_type(m);
    char swr[12];
    antenna_marker_readout(m,swr,sizeof swr);
    if(!force && last[m].hz==hz && last[m].enabled==enabled &&
       last[m].selected==selected && last[m].type==type && !strcmp(last[m].swr,swr))continue;
    if(!force && ((menu==antenna_manual_items && last[m].type!=type) ||
                  (menu==antenna_remove_items && last[m].enabled!=enabled)))draw_menu_button(menu,m);
    last[m].type=type;last[m].hz=hz;last[m].enabled=enabled;last[m].selected=selected;
    strcpy(last[m].swr,swr);
    int y=60+42*m;
    uint16_t color=antenna_marker_colors[m];
    nt35510_fill(12,y,PLOT_RIGHT_OPEN-24,32,THEME_BACKGROUND);
    if(selected)nt35510_fill(18,y+2,4,20,color);
    char id[]={'M',(char)('1'+m),0}, frequency_text[20];
    marker_column(id,MARKER_ID_X,y,color);
    marker_column(type,MARKER_TYPE_X,y,enabled || searching?color:0xb618);
    if(searching)marker_column("Searching",MARKER_FREQ_X,y,0xb618);
    if(enabled){
      snprintf(frequency_text,sizeof frequency_text,"%u.%06u",hz/1000000,hz%1000000);
      number_at(MARKER_FREQ_X+82,y,frequency_text,color);
      if(swr[0]==S_INFINITY[0])marker_column(swr,MARKER_SWR_X,y,color);
      else number_at(MARKER_SWR_X+30,y,swr,color);
    }
  }
}
static int menu_disabled(const menuitem_t *menu,int row)
{
  if(menu==file_items && row>=0 && row<7)
    return row<TRACE_PAGE?row>=file_count:row==TRACE_PAGE?!file_page:file_count<=TRACE_PAGE;
  if(menu==view_items && (row==0 || row==1))
    return row?view_cursor+1>=saved_view.count:!view_cursor;
#ifdef NANOVNA_CAL_STORAGE_READONLY
  if(menu==marker_sets_items && row>=3 && row<6)return 1;
#endif
  if(menu==marker_sets_items && row>=0 && row<3)return !marker_set_used(row);
  if(menu==baseline_items && row==0)return !antenna_ref_action_ready(0,REF_CAPTURE);
  if(menu==baseline_items && row==1)return !mode_ref_matches();
  if(menu==cal_sources && row==AUTO_CAL_MASTER && instrument_mode==MODE_VNA)return 1;
  if(menu==menu_cal && row==6 && menu[row].type==MT_CALLBACK && instrument_mode>MODE_SMITH)return 1;
  if(menu==menu_cal && row==2 && cal_captured && !cal_age_known)return 1;
  if(menu==menu_calop && row>=3 && row<5)return instrument_mode!=MODE_VNA;
  if(menu==antenna_kind_items && row==3)return active_marker<0;
  if(menu==antenna_marker_items && row==3 && active_marker>=0)return antenna_marker_is_auto(active_marker);
  if(menu==antenna_remove_items && row>=0 && row<MARKER_COUNT)return !antenna_marker_bank()[row].enabled;
  return menu==antenna_ref_actions && row>=0 && row<(int)sizeof ref_menu_action && !antenna_ref_action_ready(ref_slot,ref_menu_action[row]);
}

void refresh_antenna_panel(void)
{
  if(ui_mode!=UI_MENU)return;
  if(menu_stack[menu_current_level]==baseline_items){
    if(ref_capture_ready!=antenna_ref_action_ready(0,REF_CAPTURE))draw_menu();
  }else if(menu_stack[menu_current_level]==antenna_ref_actions){
    if(ref_capture_ready!=antenna_ref_action_ready(ref_slot,0))draw_menu();
  } else draw_marker_rows(0);
}
int cal_guide_open(void)
{
  if(ui_mode!=UI_MENU)return 0;
  const menuitem_t *m=menu_stack[menu_current_level];
  return m==guard_items || m==cal_sources || m==menu_cal || m==menu_calop || m==menu_cal_step;
}

static void port_arrow(int y,int port)
{
  for(int i=0;i<16;i++)nt35510_fill(i,y-i,1,2*i+1,0x5dff);
  nt35510_fill(16,y-3,30,7,0x5dff);
  panel_text(y+20,port==1?"PORT 1":"PORT 2",0x5dff);
}

static void draw_cal_age(void)
{
  char buf[48];
  if(cal_minutes)snprintf(buf,sizeof buf,"Calibration age: %u min",(unsigned)cal_minutes);
  else strcpy(buf,"Calibration age: under 1 min");
  nt35510_fill(12,101,PLOT_RIGHT_OPEN-24,36,THEME_BACKGROUND);
  panel_text(103,buf,0xb618);
}

static void cal_update_age(void)
{
  if(!cal_age_known)return;
  uint32_t elapsed=(HAL_GetTick()-cal_last_tick)/60000u;
  if(!elapsed)return;
  cal_last_tick+=elapsed*60000u;
  cal_minutes+=elapsed;
  if(cal_guide_open() && menu_stack[menu_current_level]!=guard_items && menu_stack[menu_current_level]!=menu_cal_step)draw_cal_age();
}

static int cal_was_open;
int cal_handle_frame(void)
{
  cal_update_age();
  if(cal_guide_open())return 1;
  if(cal_was_open){
    cal_was_open=0;
    redraw_frame();
    force_set_markmap();
    if(ui_mode==UI_MENU)draw_menu();
  }
  return 0;
}
static const char *cal_correction_label(void)
{
  unsigned required=cal_required();
  unsigned saved=(cal_status & CAL_STANDARD_MASK)>>CAL_STANDARD_SHIFT;
  if((cal_captured && !cal_age_known) ||
     (saved && (saved&required)!=required))
    return "Correction partial";
  return cal_status&CALSTAT_APPLY?"Correction on":"Correction off";
}

static void draw_cal_guide(void)
{
  char buf[64];
  const menuitem_t *m=menu_stack[menu_current_level];
  nt35510_fill(0,0,PLOT_RIGHT_OPEN,PANEL_HEIGHT,THEME_BACKGROUND);
  if(m==guard_items){
    panel_text(24,menu_calop[guard_step].label,0xffff);
    panel_text(100,"Stable but outside expected range.",0xfe8a);
    panel_text(152,"Check the standard before accepting.",0xffff);
    return;
  }
  if(m==menu_cal_step){
    static const char *const instructions[]={
      "Leave PORT 1 open.",
      "Fit the SHORT standard to PORT 1.",
      "Fit a 50 " S_OHM " LOAD to PORT 1.",
      "Fit a 50 " S_OHM " LOAD to each port.",
      "Connect PORT 1 directly to PORT 2."
    };
    snprintf(buf,sizeof buf,creating_master?"Master   %s":"Calibrate   %s",menu_calop[cal_step].label);
    panel_text(18,buf,0xffff);
    port_arrow(106,1);
    if(cal_step>=3)port_arrow(353,2);
    if(creating_master){
      panel_text(380,"10 kHz - 2.7 GHz    2 204 points",0xb618);
      panel_text(421,cal_feedback?"Center button stops capture":"Replaces master after LOAD",0xb618);
    }
    panel_text(201,instructions[cal_step],0xffff);
    panel_text(247,cal_feedback?cal_feedback:"Press CAL when ready.",0xfe8a);
    return;
  }
  panel_text(16,"Calibration",0xffff);
  panel_text(64,cal_correction_label(),0xb618);
  if(cal_source && (cal_status&CALSTAT_APPLY)){
    if(cal_source==CAL_SOURCE_MASTER)strcpy(buf,"Master calibration");
    else snprintf(buf,sizeof buf,"Slot %d%s",cal_source-1,cal_status&CALSTAT_INTERPOLATED?" INT":"");
    panel_text(360,buf,0x67d2);
  }
  if(cal_age_known)draw_cal_age();
  else if(cal_status && !cal_captured)panel_text(103,"Calibration age unknown",0xb618);
  for(unsigned i=0;i<(instrument_mode==MODE_VNA?5u:3u);i++){
    panel_text(162+38*i,menu_calop[i].label,0xffff);
    unsigned captured=cal_captured | ((cal_status & CAL_STANDARD_MASK)>>CAL_STANDARD_SHIFT);
    int measured=captured & (1u<<cal_order[i]);
    menu_text(measured?"Captured":cal_status && !captured?"Unknown":"Pending",
               205,162+38*i,measured?0x67d2:0xb618,THEME_BACKGROUND);
  }
  panel_text(400,cal_feedback?cal_feedback:
    m==cal_sources?(instrument_mode==MODE_VNA?"Transmission uses slots.":"Master uses FILE/MASTER.CAL"):
    m==menu_cal && cal_auto_interpolate==AUTO_CAL_MASTER && instrument_mode<=MODE_SMITH?
      (cal_status?"Master on range or point changes.":"Check FILE/MASTER.CAL"):
    m==menu_cal?(cal_auto_interpolate?"Auto Cal on range or point changes.":"Auto Cal off. Load a slot manually."):
    cal_age_known?"Calibration complete.":
    "Correction starts after all listed steps.",0xfe8a);
}

int version_open(void)
{
  return ui_mode==UI_MENU && menu_stack[menu_current_level]==version_items;
}
void version_battery(void)
{
  if(!version_open())return;
  char buf[40]="Unavailable";
  if(vbat)snprintf(buf,sizeof buf,"~%u%%   %d.%02d V",vbat2bati(vbat),vbat/1000,vbat%1000/10);
  nt35510_fill(190,268,250,32,THEME_BACKGROUND);
  menu_text_at(buf,190,268,0xfe8a,THEME_BACKGROUND,26);
}
static void version_space(const char *title,int y,unsigned free_bytes,unsigned total)
{
  char buf[48]="Unavailable";
  if(total){
    unsigned pc=((uint64_t)free_bytes*10000+total/2)/total;
    unsigned unit=total>1024*1024 ? 1024 : 1;
    snprintf(buf,sizeof buf,"%u.%02u%%   %u / %u %s",pc/100,pc%100,
             free_bytes/unit,total/unit,unit==1?"B":"KiB");
    group_readout(buf,sizeof buf);
  }
  menu_text_at(title,20,y,0xb618,THEME_BACKGROUND,22);
  menu_text_at(buf,145,y,0xffff,THEME_BACKGROUND,20);
}
static void draw_version(void)
{
  char buf[48];
  nt35510_fill(0,0,PLOT_RIGHT_OPEN,PANEL_HEIGHT,THEME_BACKGROUND);
  panel_text(16,"NanoVNA-F",0xffff);
  static const char *const keys[]={"Firmware","Build target","Display","Sweep","Acquisition","Chart redraw","Battery","Preferences"};
  for(unsigned i=0;i<8;i++)menu_text_at(keys[i],20,64+34*i,0xb618,THEME_BACKGROUND,26);
  menu_text_at(APP_VERSION,190,64,0xffff,THEME_BACKGROUND,26);
#ifdef NANOVNA_HW32
  menu_text_at("HW3.2",190,98,0xffff,THEME_BACKGROUND,26);
#else
  menu_text_at("HW3.1 / STM32F103VE",190,98,0xffff,THEME_BACKGROUND,26);
#endif
  snprintf(buf,sizeof buf,"%u x %u",VIEW_WIDTH,VIEW_HEIGHT);
  menu_text_at(buf,190,132,0xffff,THEME_BACKGROUND,26);
  snprintf(buf,sizeof buf,"%u points",antenna_points());
  menu_text_at(buf,190,166,0xffff,THEME_BACKGROUND,26);
  snprintf(buf,sizeof buf,"%u ms",antenna_sweep_ms);
  menu_text_at(buf,190,200,0xffff,THEME_BACKGROUND,26);
  snprintf(buf,sizeof buf,"%u ms (full)",full_redraw_ms);
  menu_text_at(buf,190,234,0xffff,THEME_BACKGROUND,26);
  version_battery();
#ifdef NANOVNA_CAL_STORAGE_READONLY
  const char *prefs="Read-only build";
#else
  const char *prefs=session_io_error?"Save failed":"Automatic";
#endif
  menu_text_at(prefs,190,302,0xffff,THEME_BACKGROUND,26);
  extern char _program_free,_program_size,_ram_free,_ram_size;
  unsigned available=0,total=0;
  trace_space(&available,&total);
  menu_text_at("Free space",20,340,0xfe8a,THEME_BACKGROUND,22);
  version_space("Program",370,(uintptr_t)&_program_free,(uintptr_t)&_program_size);
  version_space("RAM",404,(uintptr_t)&_ram_free,(uintptr_t)&_ram_size);
  version_space("Files",438,available,total);
}
static void draw_antenna_panel(void)
{
  static int previous;
  if(lcr_open() && menu_stack[menu_current_level]!=guard_items){previous=1;lcr_draw();return;}
  if(version_open()){previous=1;draw_version();return;}
  if(cal_guide_open()){cal_was_open=1;draw_cal_guide();previous=1;return;}
  int open=antenna_panel_open();
  if(previous && !open) antenna_invalidate();
  previous=open;
  if(!open)return;
  char buf[64];
  nt35510_fill(0,0,PLOT_RIGHT_OPEN,PANEL_HEIGHT,THEME_BACKGROUND);
  const menuitem_t *menu=menu_stack[menu_current_level];
#ifdef NANOVNA_HW32
  if(menu==clock_items){
    panel_text(22,"Date and time",0xffff);
    unsigned d=clock_edit.date,t=clock_edit.time;
    snprintf(buf,sizeof buf,"%04u-%02u-%02u     %02u:%02u:%02u",d/10000,d/100%100,d%100,t/10000,t/100%100,t%100);
    panel_text(100,buf,0x5dff);
    panel_text(180,clock_status,0xffff);
    return;
  }
#endif
  if(menu==view_items){
    trace_plot(trace_names[file_slot]);
  }else if(menu==file_items){
    snprintf(buf,sizeof buf,"Saved %s traces   Page %u",instrument_mode==MODE_VNA?"S21":"S11",file_page+1);
    panel_text(18,buf,0xffff);
    panel_text(90,file_count<0?"Storage unavailable":!file_count?"No saved traces":
      "Choose a file to view.",0xb618);
    if(file_count>0)panel_text(140,"Tap the plot to inspect a point.",0xb618);
    panel_text(215,setup_error,0xfe8a);
  }else if(menu==baseline_items){
    ref_capture_ready=antenna_ref_action_ready(0,REF_CAPTURE);
    panel_text(18,"Reference",0xffff);
    panel_text(90,!mode_ref_present()?"No trace saved":mode_ref_matches()?"Reference matches sweep":"Sweep grid or calibration differs",0xb618);
    panel_text(140,zero_modes && mode_ref_matches()?"Zero on":"Zero off",0x5dff);
    if(ref_save_failed)panel_text(260,"Could not save a completed sweep.",0xfca0);
  }else if(marker_panel(menu)){
    marker_column("Marker",MARKER_ID_X,16,0xffff);
    marker_column("Type",MARKER_TYPE_X,16,0xffff);
    marker_column("Frequency (MHz)",MARKER_FREQ_X,16,0xffff);
    marker_column(mode_unit(),MARKER_SWR_X,16,0xffff);
    draw_marker_rows(1);
    if(menu==antenna_manual_items)panel_text(405,"Select a marker to edit or pin.",0xb618);
    else if(menu==antenna_remove_items)panel_text(405,"Delete which marker?",0xb618);
    else if(menu==marker_sets_items)return;
    else if(menu==antenna_marker_items)panel_text(405,"Solid = manual    Outline = auto",0xb618);
    else {
      snprintf(buf,sizeof buf,"Auto %s   Count %d",
        antenna_auto_kind==0?"Dips":antenna_auto_kind==1?"Peaks":"Both",antenna_auto_count);
      panel_text(391,buf,0xb618);
    }
  } else if(menu_stack[menu_current_level]==antenna_axis_items){
    panel_text(18,"Vertical SWR limits",0xffff);
    for(int i=0;i<2;i++){
      unsigned limit=i ? antenna_high : antenna_low;
      snprintf(buf,sizeof buf,"%u.%u",limit/10,limit%10);
      setting_row(75+38*i,i?"Upper":"Lower",buf,"",0xffff);
    }
  } else if(draft_panel()){
    panel_text(18,"Sweep setup",0xffff);
    uint32_t span=draft.hi-draft.lo;
    uint_row(70,"Start",draft.lo,"Hz",0xffff);
    uint_row(103,"Stop",draft.hi,"Hz",0xffff);
    uint_row(149,"Centre",draft.lo+span/2,"Hz",0xd69a);
    uint_row(182,"Span",span,"Hz",0xd69a);
    sampling_rows(draft.points,1);
    const char *hint=menu_stack[menu_current_level]==antenna_draft_bands ?
      "Tap the selected band again to use it" : "";
    panel_text(375,setup_error[0]?setup_error:hint,0xb618);
    if(menu_stack[menu_current_level]==antenna_density_items){
      snprintf(buf,sizeof buf,"Max %u points   |   Max frequency %u MHz",
               mode_point_limit(),mode_frequency_limit()/1000000);
      group_readout(buf,sizeof buf);
      panel_text(425,buf,0xd69a);
    }
  }else if(menu_stack[menu_current_level]==antenna_ref_actions){
    antenna_ref_info_t info=antenna_ref_info(ref_slot);
    int saved=info.count!=0;
    snprintf(buf,sizeof buf,"Reference %c",'A'+ref_slot);
    panel_text(20,buf,saved?info.color:0xffff);
    ref_capture_ready=antenna_ref_action_ready(ref_slot,0);
    const char *visibility=saved?(antenna_ref_visible(ref_slot)?"Trace visible":"Trace hidden"):"No trace captured";
    panel_text(80,visibility,0xb618);
    reference_detail(183,"Start",info.start,"Hz",saved);
    reference_detail(226,"Stop",info.stop,"Hz",saved);
    reference_detail(269,"Points",info.count,"",saved);
    if(saved)panel_text(321,(info.calibration&CALSTAT_APPLY)?"Calibrated":"Not calibrated",0xd69a);
    if(info.session_only){
      panel_text(395,saved?"Trace not saved.":"Deletion not saved.",0xfca0);
#ifdef NANOVNA_CAL_STORAGE_READONLY
      panel_text(431,"Storage is read-only in this build.",0xb618);
#else
      if(ref_save_failed)panel_text(431,"Save failed. Tap Save to retry.",0xb618);
#endif
    } else if(saved)panel_text(395,"Trace saved.",0xb618);
  }
}

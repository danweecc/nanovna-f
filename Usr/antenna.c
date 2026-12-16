/* Native-pixel S11 view. Measurements are published only after a complete sweep. */
#include "display_layout.h"
#include "antenna.h"
#include "system.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>


#define W VIEW_WIDTH
#define TOP ANTENNA_PLOT_TOP
#define BOTTOM ANTENNA_PLOT_BOTTOM
#define TILE 32
#define COLS ((PANEL_WIDTH+TILE-1)/TILE)
#define ROWS ((PANEL_HEIGHT+TILE-1)/TILE)
#define BACK THEME_BACKGROUND
#define STATUS_GREEN 0x67d2
#define WARNING_RED 0xf986
#define INK 0xef7d
#define MUTED 0xb618
#define GOLD 0xfe8a
#define MISSING (-1)
#define OLD_REF_MAGIC 0x41524631u
#define REF_MAGIC 0x41524632u

capture_t saved_view;
unsigned view_cursor;
uint8_t view_selected;

typedef struct {
  uint32_t magic, generation;
  capture_t sweep;
  uint8_t visible, color, pad[2];
  uint32_t crc;
} reference_t;

_Static_assert(sizeof(reference_t)<=2048-4,"reference fits internal page");
static capture_t live;
static reference_t refs[2];
static const reference_t *baseline;
uint8_t zero_modes;
static int zero_active(void);
static uint8_t ref_session_only[2];
static union {
  uint8_t flash_sector[4096];
  int16_t rectangular[3][PANEL_WIDTH];
  int16_t smith[2*ANTENNA_POINTS-1][2];
} geometry;
#define curve geometry.rectangular
/* Distance into an eight-pixel dot pattern, in sixteenths of a pixel. */
enum { DOT_PERIOD = 8*16, DOT_INK = 2*16 };
static uint8_t ref_tile_phase[2][COLS];
static __fp16 ratios[ANTENNA_POINTS];
static uint32_t dirty[ROWS];
static uint8_t excluded_auto_slots;
static uint8_t last_peak[MARKER_COUNT];
static uint8_t redraw = 1, data_changed = 1, auto_mask;
static int last_width;
static int axis_low = 10, axis_high = 40;
unsigned antenna_low = 10, antenna_high = 50;
uint8_t antenna_auto_kind, antenna_auto_count, antenna_sinc, antenna_thin, antenna_scale;
uint32_t antenna_sweep_ms;
static unsigned timed_points = 101;
const uint16_t antenna_marker_colors[MARKER_COUNT] = {
  0x5dff, 0xfca0, 0xb39f, 0x67d2, 0xfc58, 0xff8b, 0xffff, 0xf986
};
static const uint16_t ref_colors[] = {0x663b, 0xfd10, 0xb39f, 0x7f34};
extern uint8_t ui_mode;
extern int antenna_panel_open(void);
extern int reference_file(int slot, int copy, void *data, unsigned size, int write);

uint8_t instrument_mode;
unsigned mode_point_limit(void){return instrument_mode==MODE_VNA?SWEEP_POINTS:ANTENNA_POINTS;}
unsigned mode_frequency_limit(void){return instrument_mode>=MODE_CW?BASE_MAX:STOP_MAX;}
static int phase_view(void){return instrument_mode==MODE_VNA && trace[uistat.current_trace].type==TRC_PHASE;}
const char *mode_unit(void)
{
  if(instrument_mode==MODE_SMITH)return "|G|";
  if(instrument_mode==MODE_VNA)return phase_view()?"deg":"dB";
  return "SWR";
}

int antenna_active(void)
{
  int t = uistat.current_trace;
  return t >= 0 && t < TRACES_MAX && trace[t].enabled &&
         (instrument_mode!=MODE_SWR || (trace[t].channel==0 && trace[t].type==TRC_SWR));
}

static int limit(int x, int lo, int hi)
{
  return x < lo ? lo : x > hi ? hi : x;
}

static float ratio(float re, float im)
{
  if (!isfinite(re) || !isfinite(im)) return NAN;
  float mag = sqrtf(re*re + im*im);
  return mag < 1 ? (1+mag)/(1-mag) : INFINITY;
}

/* Large antenna sweeps have their own marker indices. The 101-point two-port
 * property layout remains readable by the existing calibration and plot paths. */
unsigned antenna_dense_count;
static uint32_t dense_start,dense_stop;
static marker_t dense_markers[MARKER_COUNT];
static __fp16 tracking[ANTENNA_POINTS][2];
plot_workspace_t plot_workspace;
#define acquiring plot_workspace.dense

unsigned antenna_points(void){return antenna_dense_count?antenna_dense_count:sweep_points;}
uint32_t antenna_frequency(unsigned i)
{
  if(!antenna_dense_count)return frequencies[i];
  return dense_start+(uint64_t)(dense_stop-dense_start)*i/(antenna_dense_count-1);
}
marker_t *antenna_marker_bank(void){return antenna_dense_count?dense_markers:markers;}
/* Auto positions belong only to the completed sweep. Never copy them
 * into another grid as manual pins or persist their clamped endpoints. */
static void discard_auto_positions(void)
{
  marker_t *bank=antenna_marker_bank();
  for(int m=0;m<MARKER_COUNT;m++)
    if(auto_mask & (1u<<m))bank[m]=(marker_t){0};
  auto_mask=0;
}

void antenna_leave_dense(void)
{
  if(!antenna_dense_count)return;
  discard_auto_positions();
  for(int m=0;m<MARKER_COUNT;m++){
    markers[m]=dense_markers[m];
    markers[m].index=(unsigned)markers[m].index*(sweep_points-1)/(antenna_dense_count-1);
  }
  /* Discard half-floats before any legacy dirty-segment comparison. */
  memset(&plot_workspace,0,sizeof plot_workspace);
  antenna_dense_count=0;
  cal_status=0;
  memset(current_props._cal_data,0,sizeof current_props._cal_data);
  live.count=0;
  antenna_invalidate();
}
static int matches_grid(void)
{
  return live.count == antenna_points() && live.start == antenna_frequency(0) &&
         live.stop == antenna_frequency(antenna_points()-1);
}

uint32_t antenna_estimate(unsigned count)
{
  return (antenna_sweep_ms ? antenna_sweep_ms : 2200u) * count / timed_points;
}

void antenna_invalidate(void)
{
  redraw = data_changed = 1;
}

/* External flash writes are synchronous under the UI lock. Only cached
 * coordinates are displaced. The next draw regenerates them from samples. */
uint8_t *antenna_sector_buffer(void)
{
  antenna_invalidate();
  return geometry.flash_sector;
}

void antenna_grid_changed(void)
{
  discard_auto_positions();
  live.count = 0;
  refresh_antenna_panel();
  antenna_invalidate();
}

static unsigned nearest_marker_index(uint32_t hz)
{
  unsigned low=0,high=antenna_points()-1;
  while(low<high){
    unsigned mid=(low+high)/2;
    if(antenna_frequency(mid)<hz)low=mid+1;else high=mid;
  }
  if(low && hz<=antenna_frequency(low) &&
     hz-antenna_frequency(low-1)<=antenna_frequency(low)-hz)low--;
  return low;
}

static int set_grid(uint32_t start, uint32_t stop, unsigned count)
{
  if (start < START_MIN || stop > mode_frequency_limit() || stop < start || count < 2 ||
      count > mode_point_limit() || (stop > start && stop-start < count-1)) return 0;
  antenna_leave_dense();
  ensure_edit_config();
  cal_status = 0;
  frequency0 = start;
  frequency1 = stop;
  sweep_points = count>SWEEP_POINTS?SWEEP_POINTS:count;
  update_frequencies();
  if(count>SWEEP_POINTS){
    cal_status=0;
    active_props=&current_props;
    dense_start=start;dense_stop=stop;
    memcpy(dense_markers,markers,sizeof dense_markers);
    antenna_dense_count=count;
    for(int m=0;m<MARKER_COUNT;m++)
      dense_markers[m].index=nearest_marker_index(dense_markers[m].frequency);
    memset(current_props.antenna_terms,0,sizeof current_props.antenna_terms);
    memset(tracking,0,sizeof tracking);
  }
  return 1;
}

int antenna_set_grid(uint32_t start,uint32_t stop,unsigned count)
{
  if(!set_grid(start,stop,count))return 0;
  cal_grid_changed();
  return 1;
}

void antenna_allow_auto_slots(void){excluded_auto_slots=0;}

void antenna_remove_marker(int m)
{
  marker_t *bank=antenna_marker_bank();
  if(!bank[m].enabled)return;
  if((auto_mask & (1u<<m)) && antenna_auto_count)antenna_auto_count--;
  auto_mask &= ~(1u<<m);
  excluded_auto_slots |= 1u<<m;
  bank[m].enabled=0;
  if(previous_marker==m)previous_marker=-1;
  if(active_marker==m){
    active_marker=-1;
    for(int i=0;i<MARKER_COUNT;i++)if(bank[i].enabled){active_marker=i;break;}
  }
  antenna_invalidate();
}

int antenna_marker_is_auto(int m){return (auto_mask & (1u<<m))!=0;}

static int pin_frequency(int m,uint32_t hz)
{
  unsigned count=antenna_points();
  if(m<0 || m>=MARKER_COUNT || antenna_marker_is_auto(m) || hz<antenna_frequency(0) || hz>antenna_frequency(count-1))return 0;
  if(active_marker!=m)previous_marker=active_marker;
  active_marker=m;
  marker_t *marker=&antenna_marker_bank()[m];
  marker->enabled=1;
  marker->frequency=hz;
  return 1;
}

__attribute__((noinline)) int antenna_fix_marker(int m,uint32_t hz)
{
  if(!pin_frequency(m,hz))return 0;
  antenna_marker_bank()[m].index=nearest_marker_index(hz);
  antenna_invalidate();
  return 1;
}

void antenna_unpin(int m)
{
  if(!antenna_marker_bank()[m].enabled || antenna_marker_is_auto(m))return;
  excluded_auto_slots &= ~(1u<<m);
  auto_mask |= 1u<<m;
  last_peak[m]=2; /* Prefer this slot for either type on its first search. */
  if(antenna_auto_count<MARKER_COUNT)antenna_auto_count++;
  antenna_auto();
  antenna_invalidate();
}

void antenna_manual(int id)
{
  if (id >= 0 && id < MARKER_COUNT) auto_mask &= ~(1u << id);
}

int antenna_has_markers(void)
{
  marker_t *bank=antenna_marker_bank();
  for (int m=0;m<MARKER_COUNT;m++)
    if (bank[m].enabled) return 1;
  return 0;
}

uint8_t antenna_tags_hidden;
uint8_t highlight_ham, marker_table;
/* The first six rows also drive the RANGE shortcuts. */
const sweep_band_t sweep_bands[]={
  {3500000,3800000,"80m"}, {7000000,7200000,"40m"},
  {14000000,14350000,"20m"}, {28000000,29700000,"10m"},
  {144000000,146000000,"2m"}, {430000000,440000000,"70cm"},
  {1800000,2000000,"160m"}, {21000000,21450000,"15m"},
  {50000000,54000000,"6m"},
  {10100000,10150000,"30m"}, {18068000,18168000,"17m"},
  {24890000,24990000,"12m"}
};
typedef struct {
  int16_t left, right, label_x;
  uint8_t index, width;
} band_span_t;
static band_span_t band_pixels[HAM_BAND_COUNT];
static unsigned visible_bands;

static void prepare_bands(uint32_t start,uint32_t stop)
{
  visible_bands=0;
  if(!highlight_ham || start>=stop)return;
  for(unsigned i=0;i<HAM_BAND_COUNT;i++){
    uint32_t lo=sweep_bands[i].lo,hi=sweep_bands[i].hi;
    if(lo>stop || hi<start)continue;
    if(lo<start)lo=start;
    if(hi>stop)hi=stop;
    band_span_t *span=&band_pixels[visible_bands];
    span->index=i;
    span->left=(uint64_t)(lo-start)*(W-1)/(stop-start);
    span->right=(uint64_t)(hi-start)*(W-1)/(stop-start);
    /* Retain the tint even when adjacent bands leave no room for text. */
    span->width=8*strlen(sweep_bands[i].name);
    int x=limit((span->left+span->right+1-span->width)/2,2,W-span->width-2);
    for(unsigned j=0;j<visible_bands;j++){
      const band_span_t *prior=&band_pixels[j];
      if(prior->width && x<prior->label_x+prior->width+4 && x+span->width+4>prior->label_x)
        span->width=0;
    }
    span->label_x=x;
    visible_bands++;
  }
}

void antenna_toggle_tags(void)
{
  antenna_tags_hidden = !antenna_tags_hidden;
}

/* With fewer than 21 samples a 5% frequency interval spans less than
 * one step. Use prominence alone on these sparse grids. */
#define SUPPORT_POINTS 21

/* Follow each shoulder until the edge or a stronger extremum. Small reversals
 * on a shoulder should not disqualify the bottom of a broad resonance. */
static float shoulder_height(int index, int step, float level, int peak)
{
  float height=0,previous=0;
  for (; index>=0 && index<live.count; index+=step) {
    float sample=ratios[index];
    if (isnan(sample)) break;
    float rise=peak ? level-sample : sample-level;
    if (rise<0 || (rise==0 && step<0)) break;
    /* A single bad reading must not manufacture a second shoulder. */
    float sustained=live.count>=SUPPORT_POINTS && previous<rise ? previous : rise;
    if (sustained>height) height=sustained;
    previous=rise;
  }
  return height;
}

/* Classify a plateau from its two neighbours. A flat run is one extremum. */
static int extremum_kind(int first, int *last)
{
  float v=ratios[first];
  *last=first;
  while (*last+1<live.count && ratios[*last+1]==v) ++*last;
  if (!isfinite(v) || *last+1>=live.count) return -1;
  float left=ratios[first-1], right=ratios[*last+1];
  if (v<left && v<right) return AUTO_DIPS;
  if (v>left && v>right) return AUTO_PEAKS;
  return -1;
}

/* Estimate the full sweep's vertical span from adjacent pairs. One
 * isolated high or low reading cannot set the scale for every marker.
 * The axis zoom and the reference overlay deliberately have no effect. */
static float marker_threshold(void)
{
  float low=INFINITY,high=-INFINITY,prev=NAN;
  for(int i=0;i<live.count;i++){
    float x=ratios[i];
    if(isfinite(x) && (live.count<SUPPORT_POINTS || isfinite(prev))){
      float a=live.count<SUPPORT_POINTS || x>prev ? x : prev;
      float b=live.count<SUPPORT_POINTS || x<prev ? x : prev;
      if(a<low)low=a;
      if(b>high)high=b;
    }
    prev=x;
  }
  return fmaxf(0.02f,(high-low)*0.05f);
}

/* Two-sided prominence is the smaller recovery on either side. On
 * adequately sampled grids require a second point inside the feature.
 * Keep the original centre frequency, including the midpoint of flats. */
static float marker_prominence(int first,int end,int kind,float threshold)
{
  int peak=kind==AUTO_PEAKS;
  float v=ratios[first];
  float p=fminf(shoulder_height(first-1,-1,v,peak),
                shoulder_height(end+1,1,v,peak));
  /* SWR diverges near total reflection. A high mismatch elsewhere
   * must not demand an enormous recovery at a well matched dip. */
  int swr=instrument_mode==MODE_SWR;
  if(swr)threshold=fminf(threshold,0.05f*(v+1));
  if(p<threshold)return 0;
  if(first==end && live.count>=SUPPORT_POINTS){
    float left=ratios[first-1],right=ratios[end+1];
    float jump=peak?v-fmaxf(left,right):fminf(left,right)-v;
    if(!isfinite(jump) || jump>0.8f*p)return 0;
  }
  if(swr){
    /* Rank by the change in reflection magnitude, |G|=1-2/(SWR+1).
     * Use the weaker shoulder. Infinite SWR has a finite limit here.
     * Work in SWR for locating the centre and for the noise test above. */
    float shoulder=peak?v-p:v+p;
    return fabsf(2/(v+1)-2/(shoulder+1));
  }
  return p;
}

/* Reserve list rows only. Unmatched searches have no sample or chart tag. */
unsigned antenna_pending_markers(void)
{
  marker_t *bank=antenna_marker_bank();
  int remaining=antenna_auto_count;
  unsigned pending=0;
  for(int m=0;m<MARKER_COUNT;m++)
    if(antenna_marker_is_auto(m))remaining--;
  for(int m=0;m<MARKER_COUNT && remaining>0;m++){
    if(bank[m].enabled || (excluded_auto_slots & (1u<<m)))continue;
    pending|=1u<<m;
    remaining--;
  }
  return pending;
}

const char *antenna_marker_type(int m)
{
  marker_t *marker=&antenna_marker_bank()[m];
  if(!marker->enabled)return "Off";
  if(auto_mask & (1u<<m))return last_peak[m]?"Auto peak":"Auto dip";
  if(matches_grid()){
    int first=marker->index, last;
    while(first>0 && ratios[first-1]==ratios[first])first--;
    if(first>0){
      int kind=extremum_kind(first,&last);
      if(kind==AUTO_DIPS)return "Manual dip";
      if(kind==AUTO_PEAKS)return "Manual peak";
    }
  }
  return "Fixed";
}

int antenna_find_marker(int direction, int kind)
{
  if (!matches_grid()) return 0;
  marker_t *bank=antenna_marker_bank();
  int m=active_marker;
  int origin=direction>0 ? -1 : live.count;
  if (m>=0 && m<MARKER_COUNT && bank[m].enabled) origin=bank[m].index;
  else {
    m=0;
    while (m+1<MARKER_COUNT && bank[m].enabled) ++m;
  }
  if(antenna_marker_is_auto(m))return 0;
  int found=-1;
  float threshold=marker_threshold();
  for (int i=1,end; i+1<live.count; i=end+1) {
    if (extremum_kind(i,&end)!=kind || !marker_prominence(i,end,kind,threshold)) continue;
    if ((direction>0 && i>origin) || (direction<0 && end<origin)) {
      found=(i+end)/2;
      if (direction>0) break;
    }
  }
  if (found<0) return 0;
  if (active_marker!=m) previous_marker=active_marker;
  active_marker=m;
  bank[m].enabled=1;bank[m].index=found;bank[m].frequency=antenna_frequency(found);
  antenna_invalidate();
  return 1;
}

void antenna_auto(void)
{
  struct candidate { int index, peak; float rank; };
  static struct candidate best[MARKER_COUNT];
  /* The frequency is authoritative. Cache a sample index for this sweep only. */
  marker_t *bank=antenna_marker_bank();
  unsigned manual=0;
  int available=0, used=0;
  for(int m=0;m<MARKER_COUNT;m++){
    if(bank[m].enabled && !antenna_marker_is_auto(m)){
      manual|=1u<<m;
      bank[m].index=nearest_marker_index(bank[m].frequency);
    }else if(!(excluded_auto_slots & (1u<<m)))++available;
  }
  int wanted = limit(antenna_auto_count, 0, available);
  float threshold=wanted && matches_grid()?marker_threshold():0;
  for (int i = 1; threshold && i+1 < live.count; i++) {
    int end;
    int kind=extremum_kind(i,&end);
    int peak=kind==AUTO_PEAKS;
    if (kind>=0 && (antenna_auto_kind==AUTO_BOTH || kind==antenna_auto_kind)) {
      float prominence=marker_prominence(i,end,kind,threshold);
      int index = (i+end)/2, pinned = 0;
      for (int m=0; m<MARKER_COUNT; m++)
        if ((manual & (1u<<m)) && bank[m].index == index) pinned = 1;
      if (!pinned && prominence>0) {
        float rank = prominence;
        int pos = 0;
        while (pos < used && best[pos].rank >= rank) pos++;
        if (pos < wanted) {
          if (used < wanted) used++;
          for (int j=used-1; j>pos; j--) best[j]=best[j-1];
          best[pos]=(struct candidate){index,peak,rank};
        }
      }
    }
    i=end;
  }
  unsigned assigned=0;
  for (int j=0; j<used; j++) {
    int slot=-1, distance=10000;
    for (int m=0; m<MARKER_COUNT; m++) {
      if ((assigned|manual|excluded_auto_slots) & (1u<<m)) continue;
      int d=(auto_mask & (1u<<m)) && (last_peak[m]==2 || last_peak[m]==best[j].peak) ?
            abs(bank[m].index-best[j].index) : 1000+m;
      if (d < distance) {distance=d; slot=m;}
    }
    if (slot<0) break;
    assigned |= 1u<<slot;
    bank[slot].enabled=1;
    bank[slot].index=best[j].index;
    bank[slot].frequency=antenna_frequency(best[j].index);
    last_peak[slot]=best[j].peak;
  }
  for (int m=0;m<MARKER_COUNT;m++)
    if ((auto_mask & ~assigned) & (1u<<m)) bank[m].enabled=0;
  auto_mask=assigned;
  if (active_marker<0 || !bank[active_marker].enabled) {
    active_marker=-1;
    for (int m=0; m<MARKER_COUNT; m++) if (bank[m].enabled) {active_marker=m;break;}
  }
}

static uint32_t reference_checksum(const void *,unsigned);
static float scalar(const capture_t *c,int i)
{
  float re=c->sample[i][0],im=c->sample[i][1];
  if(instrument_mode==MODE_SWR)return ratio(re,im);
  float power=re*re+im*im;
  if(instrument_mode==MODE_SMITH)return sqrtf(power);
  if(phase_view())return atan2f(im,re)*57.2957795f;
  return isfinite(power)?10*log10f(fmaxf(power,1e-16f)):NAN;
}

int mode_ref_present(void){return baseline!=NULL;}
int mode_ref_matches(void)
{
  const reference_t *r=baseline;
  return instrument_mode==MODE_VNA && r && r->sweep.count==antenna_points() && r->sweep.start==antenna_frequency(0) &&
    r->sweep.stop==antenna_frequency(antenna_points()-1) && r->sweep.calibration==
    cal_status;
}
static int zero_active(void)
{
  return zero_modes && mode_ref_matches();
}
static void update_values(void)
{
  int zero=zero_active();
  for(int i=0;i<live.count;i++){
    float value=scalar(&live,i);
    if(zero){
      value-=scalar(&baseline->sweep,i);
      if(phase_view()){if(value>180)value-=360;else if(value< -180)value+=360;}
    }
    ratios[i]=value;
  }
}
void mode_ref_toggle(void)
{
  if(mode_ref_matches())zero_modes^=1;
  update_values();
  antenna_auto();
  antenna_invalidate();
}
extern const void *mode_ref_page(unsigned slot,unsigned copy);
int mode_ref_save(void)
{
  if(!matches_grid())return 0;
  if(instrument_mode!=MODE_VNA)return 0;
  reference_t *r=(void*)lcd_buffer;
  memset(r,0,sizeof *r);
  r->magic=REF_MAGIC;
  r->generation=baseline?baseline->generation+1:1;
  r->sweep=live;
  r->crc=reference_checksum(r,offsetof(reference_t,crc));
  if(!ref_flash_io(3,r->generation&1,r,sizeof *r,1))return 0;
  baseline=mode_ref_page(3,r->generation&1);
  update_values();antenna_auto();antenna_invalidate();
  return 1;
}

__attribute__((noipa)) void antenna_complete(uint32_t duration)
{
  if (!antenna_active() || instrument_mode>=MODE_CW) return;
  live.count=antenna_points();
  live.start=antenna_frequency(0);
  live.stop=antenna_frequency(antenna_points()-1);
  live.calibration=cal_status;
  if(antenna_dense_count)
    memcpy(live.sample,acquiring,live.count*sizeof acquiring[0]);
  else for(int i=0;i<live.count;i++)
    for(int k=0;k<2;k++)live.sample[i][k]=measured[instrument_mode==MODE_VNA][i][k];
  update_values();
  if (duration) {antenna_sweep_ms=duration;timed_points=antenna_points();}
  antenna_auto();
  refresh_antenna_panel();
  data_changed=1;
}

static uint32_t reference_checksum(const void *data,unsigned size)
{
  const uint8_t *bytes=data;
  uint32_t h=2166136261u;
  for(unsigned i=0;i<size;i++)h=(h^bytes[i])*16777619u;
  return h;
}

/* The reference and calibration I/O paths run under the UI/sweep mutex.
 * Reuse the LCD transfer area while drawing is suspended. */
typedef struct {
  uint32_t magic,generation,start,stop;
  uint16_t count,calibration;
  float sample[SWEEP_POINTS][2];
  uint8_t visible,color,pad[2];
  uint32_t crc;
} old_reference_t;
_Static_assert(sizeof(reference_t)+sizeof(old_reference_t)<=sizeof lcd_buffer,"reference I/O buffer");
void antenna_restore_refs(void)
{
  for(unsigned copy=0;copy<2;copy++){
    const reference_t *r=mode_ref_page(3,copy);
    if(r && r->magic==REF_MAGIC && r->sweep.count>=2 && r->sweep.count<=ANTENNA_POINTS &&
       r->crc==reference_checksum(r,offsetof(reference_t,crc)) &&
       (!baseline || (int32_t)(r->generation-baseline->generation)>0))baseline=r;
  }
  reference_t *tmp=(void*)lcd_buffer;
  old_reference_t *old=(void*)(tmp+1);
  for(int s=0;s<2;s++)for(int copy=0;copy<2;copy++){
    if(reference_file(s,copy,tmp,sizeof *tmp,0)){
      if(tmp->magic!=REF_MAGIC || tmp->crc!=reference_checksum(tmp,offsetof(reference_t,crc)))continue;
    }else{
      if(!reference_file(s,copy,old,sizeof *old,0) || old->magic!=OLD_REF_MAGIC ||
         old->count>SWEEP_POINTS || old->crc!=reference_checksum(old,offsetof(old_reference_t,crc)))continue;
      memset(tmp,0,sizeof *tmp);
      tmp->magic=REF_MAGIC;tmp->generation=old->generation;
      tmp->sweep.start=old->start;tmp->sweep.stop=old->stop;
      tmp->sweep.count=old->count;tmp->sweep.calibration=old->calibration;
      tmp->visible=old->visible;tmp->color=old->color;
      for(int i=0;i<old->count;i++)for(int k=0;k<2;k++)tmp->sweep.sample[i][k]=old->sample[i][k];
    }
    if(tmp->color>=4 || tmp->sweep.count>ANTENNA_POINTS || tmp->sweep.count==1 ||
       tmp->sweep.stop<tmp->sweep.start)continue;
    if(!refs[s].magic || (int32_t)(tmp->generation-refs[s].generation)>0)refs[s]=*tmp;
  }
}

int antenna_ref_action_ready(int slot,int action)
{
  if(slot<0 || slot>1 || action<REF_CAPTURE || action>REF_SAVE)return 0;
  if(action==REF_SAVE){
#ifdef NANOVNA_CAL_STORAGE_READONLY
    return 0;
#else
    return ref_session_only[slot] && refs[slot].magic==REF_MAGIC;
#endif
  }
  return action==REF_CAPTURE ? matches_grid() : refs[slot].sweep.count!=0;
}

int antenna_ref_visible(int s) {return refs[s].visible && refs[s].sweep.count;}
antenna_ref_info_t antenna_ref_info(int slot)
{
  const reference_t *r=&refs[slot];
  return (antenna_ref_info_t){r->sweep.start,r->sweep.stop,r->sweep.count,r->sweep.calibration,
                              ref_colors[r->color],ref_session_only[slot]};
}

int antenna_reference(int s,int action)
{
  if (!antenna_ref_action_ready(s,action)) return 0;
  reference_t *next=(void*)lcd_buffer;
#ifndef NANOVNA_CAL_STORAGE_READONLY
  if(action==REF_SAVE){
    reference_t *r=&refs[s];
    unsigned copy=r->generation&1;
    if(!reference_file(s,copy,r,sizeof *r,1) ||
       !reference_file(s,copy,next,sizeof *next,0) || memcmp(next,r,sizeof *r))return 0;
    ref_session_only[s]=0;
    return 1;
  }
#endif
  *next=refs[s];
  if (action==REF_CAPTURE) {
    next->sweep=live;
    next->visible=1;
    if (!next->magic) next->color=s;
  } else if (action==REF_TOGGLE) next->visible=!next->visible;
  else if (action==REF_COLOUR) next->color=(next->color+1)%4;
  else {next->visible=0;next->sweep.count=0;}
  next->magic=REF_MAGIC;
  /* Retry the same disk copy until a generation is durably written. */
  if(!ref_session_only[s])next->generation++;
  next->crc=reference_checksum(next,offsetof(reference_t,crc));
#ifndef NANOVNA_CAL_STORAGE_READONLY
  /* A new capture is private to this session until Save. Keep display edits
   * to an unsaved capture in RAM as well. Delete retains its slot semantics. */
  if(action==REF_CAPTURE || (ref_session_only[s] && action!=REF_DELETE))
    ref_session_only[s]=1;
  else
    ref_session_only[s]=!reference_file(s,next->generation&1,next,sizeof *next,1);
#else
  ref_session_only[s]=1;
#endif
  refs[s]=*next;
  antenna_invalidate();
  return 1;
}

/* One turn is exactly 10^12 Hz.ps. Reduce in these units before
 * converting to radians, so even long delays retain their fractional turn.
 * The binary32 significand times a 32-bit frequency fits in 56 bits. */
void delay_rotation(uint32_t hz,float ps,float *cosine,float *sine)
{
  if(!isfinite(ps)){*cosine=*sine=NAN;return;}
  double quarters;
  if(fabsf(ps)<1024){
    quarters=(double)hz*fabsf(ps)*4e-12;
  }else{
    uint32_t bits;
    memcpy(&bits,&ps,sizeof bits);
    int shift=(int)((bits>>23)&255)-150;  /* unbiased exponent minus 23 */
    uint64_t product=(uint64_t)hz*((bits&0x7fffff)|0x800000);
    uint64_t period=1000000000000ULL;
    if(shift<0)period<<=-shift; /* at most 13 bits */
    product%=period;
    while(shift-- > 0){
      product*=2;
      if(product>=period)product-=period;
    }
    quarters=(double)product*4/(double)period;
  }
  /* Nearest quadrant bounds |x| by pi/4. The first omitted Taylor
   * terms are below 4e-13, well below binary32 measurement precision. */
  int q=(int)(quarters+0.5);
  double x=(quarters-q)*(M_PI/2), z=x*x;
  static const double series[][2]={
    {1,1},{-1./2,-1./6},{1./24,1./120},{-1./720,-1./5040},
    {1./40320,1./362880},{-1./3628800,-1./39916800},{1./479001600,1./6227020800.}
  };
  double even=0,odd=0;
  for(int i=6;i>=0;i--){
    even=series[i][0]+z*even;
    odd=series[i][1]+z*odd;
  }
  float c=even,s=x*odd;
  if(q&1){float tmp=c;c=-s;s=tmp;}
  if(q&2){c=-c;s=-s;}
  *cosine=c;
  *sine=ps<0?-s:s;
}

/* One-port SOL calibration. The first two half arrays share the legacy
 * coefficient workspace; the third is antenna-only. Arithmetic is float32. */
typedef struct {float re,im;} complex_pair;
static complex_pair multiply(complex_pair a,complex_pair b)
{
  return (complex_pair){a.re*b.re-a.im*b.im,a.im*b.re+a.re*b.im};
}
static complex_pair divide(complex_pair a,complex_pair b)
{
  float d=b.re*b.re+b.im*b.im;
  return (complex_pair){(a.re*b.re+a.im*b.im)/d,(a.im*b.re-a.re*b.im)/d};
}
static __fp16 *term_at(int term,int i)
{
  return term==2?tracking[i]:current_props.antenna_terms[term][i];
}
static complex_pair term_value(int term,int i)
{
  __fp16 *p=term_at(term,i);
  return (complex_pair){p[0],p[1]};
}
void antenna_coefficient(int term,int i,float out[2])
{
  complex_pair v=term_value(term,i);
  out[0]=v.re;out[1]=v.im;
}
void antenna_read_sample(int i,float out[2])
{
  if(i>=live.count || !matches_grid()){out[0]=out[1]=NAN;return;}
  out[0]=live.sample[i][0];out[1]=live.sample[i][1];
}
/* Convert LOAD, OPEN, SHORT to directivity, source match and tracking.
 * A bare fixture open is ideal. Sweep kits model 50 fF of open capacitance. */
static void solve_osl(complex_pair t[3],float z)
{
  complex_pair ed=t[0],o=t[1],s=t[2];
  o.re-=ed.re;o.im-=ed.im;s.re-=ed.re;s.im-=ed.im;
  float d=1+z*z;
  complex_pair num=multiply(o,(complex_pair){(1-z*z)/d,2*z/d});
  num.re+=s.re;num.im+=s.im;
  t[1]=divide(num,(complex_pair){o.re-s.re,o.im-s.im});
  t[2]=multiply(s,(complex_pair){-1-t[1].re,-t[1].im});
}

/* Slot calibration also supports partial kits and two-port terms. */
void cal_done(void)
{
  cal_forget_age();
  if(antenna_dense_count){antenna_finish_cal();return;}
  ensure_edit_config();
  unsigned flags=cal_status,os=flags&(CALSTAT_OPEN|CALSTAT_SHORT);
  const complex_pair one={1,0},zero={0,0};
  for(int i=0;i<sweep_points;i++){
    complex_pair t[5];
    for(int k=0;k<5;k++)memcpy(&t[k],cal_data[k][i],sizeof *t);
    if(!(flags&CALSTAT_LOAD))t[0]=zero;
    if(os==(CALSTAT_OPEN|CALSTAT_SHORT))
      solve_osl(t,6.2832f*frequencies[i]*50e-15f*50);
    else{
      if(os==CALSTAT_OPEN)t[2]=(complex_pair){t[1].re-t[0].re,t[1].im-t[0].im};
      else if(os)t[2]=(complex_pair){t[0].re-t[2].re,t[0].im-t[2].im};
      else t[2]=one;
      t[1]=zero;
    }
    if(!(flags&CALSTAT_ISOLN))t[4]=zero;
    if(flags&CALSTAT_THRU){
      complex_pair thru={t[3].re-t[4].re,t[3].im-t[4].im};
      t[3]=divide(one,multiply((complex_pair){1-t[1].re,-t[1].im},thru));
    }else t[3]=one;
    for(int k=0;k<5;k++)memcpy(cal_data[k][i],&t[k],sizeof *t);
  }
  if(os==(CALSTAT_OPEN|CALSTAT_SHORT))flags=(flags&~CALSTAT_OPEN)|CALSTAT_ES;
  if(os)flags=(flags&~CALSTAT_SHORT)|CALSTAT_ER;
  if(flags&CALSTAT_THRU)flags=(flags&~CALSTAT_THRU)|CALSTAT_ET;
  cal_status=flags|CALSTAT_APPLY;
}

static complex_pair correct_s11(complex_pair v,const complex_pair t[3])
{
  v.re-=t[0].re;v.im-=t[0].im;
  complex_pair d=multiply(v,t[1]);
  return divide(v,(complex_pair){d.re+t[2].re,d.im+t[2].im});
}

void sweep_correct_s11(int i,float z[2])
{
  complex_pair terms[3];
  for(int k=0;k<3;k++)
    terms[k]=antenna_dense_count?term_value(k,i):(complex_pair){cal_data[k][i][0],cal_data[k][i][1]};
  complex_pair v=correct_s11((complex_pair){z[0],z[1]},terms);
  z[0]=v.re;z[1]=v.im;
}

static void rotate_s11(uint32_t hz,float z[2])
{
  complex_pair rot;
  delay_rotation(hz,electrical_delay,&rot.re,&rot.im);
  complex_pair v=multiply((complex_pair){z[0],z[1]},rot);
  z[0]=v.re;z[1]=v.im;
}

int lcr_correct(uint32_t hz,float z[2],const float fixture[3][2])
{
  if(fixture){
    complex_pair terms[3];
    memcpy(terms,fixture,sizeof terms);
    solve_osl(terms,0);
    complex_pair v=correct_s11((complex_pair){z[0],z[1]},terms);
    z[0]=v.re;z[1]=v.im;
    return 2;
  }
  int i=nearest_marker_index(hz);
  if(!(cal_status&CALSTAT_APPLY) || antenna_frequency(i)!=hz)return 0;
  sweep_correct_s11(i,z);
  if(electrical_delay!=0)rotate_s11(hz,z);
  return 1;
}

void antenna_store_sample(int i,const float sample[2])
{
  float z[2]={sample[0],sample[1]};
  if(cal_status&CALSTAT_APPLY)sweep_correct_s11(i,z);
  if(electrical_delay!=0)rotate_s11(antenna_frequency(i),z);
  acquiring[i][0]=z[0];acquiring[i][1]=z[1];
}
void antenna_store_standard(int standard,const float raw[][2])
{
  for(unsigned i=0;i<antenna_dense_count;i++){
    __fp16 *p=term_at(standard,i);
    p[0]=raw[i][0];p[1]=raw[i][1];
  }
}

int antenna_collect(int standard)
{
  if(standard<CAL_LOAD || standard>CAL_SHORT || !matches_grid() ||
     (live.calibration&CALSTAT_APPLY) || electrical_delay!=0)return 0;
  for(int i=0;i<live.count;i++)
    if(!isfinite((float)live.sample[i][0]) || !isfinite((float)live.sample[i][1]))return 0;
  if(cal_status&(CALSTAT_ES|CALSTAT_ER))cal_status=0;
  for(int i=0;i<live.count;i++)memcpy(term_at(standard,i),live.sample[i],sizeof live.sample[i]);
  cal_status|=1u<<standard;
  return 1;
}
typedef __fp16 master_terms_t[3][2];
static int valid_terms(const master_terms_t v)
{
  for(int k=0;k<3;k++)for(int p=0;p<2;p++)
    if(!isfinite((float)v[k][p]))return 0;
  return v[2][0] || v[2][1];
}

static int solve_half(master_terms_t v,unsigned hz)
{
  complex_pair t[3];
  for(int k=0;k<3;k++)t[k]=(complex_pair){v[k][0],v[k][1]};
  solve_osl(t,6.2832f*hz*50e-15f*50);
  for(int k=1;k<3;k++){v[k][0]=t[k].re;v[k][1]=t[k].im;}
  return valid_terms(v);
}

int antenna_finish_cal(void)
{
  const int standards=CALSTAT_LOAD|CALSTAT_OPEN|CALSTAT_SHORT;
  if((cal_status&standards)!=standards)return 0;
  /* Validate the whole grid before replacing captured standards in place. */
  for(int pass=0;pass<2;pass++)for(unsigned i=0;i<antenna_dense_count;i++){
    master_terms_t v;
    for(int k=0;k<3;k++)memcpy(v[k],term_at(k,i),sizeof v[k]);
    if(!solve_half(v,antenna_frequency(i)))return 0;
    if(pass)for(int k=1;k<3;k++)memcpy(term_at(k,i),v[k],sizeof v[k]);
  }
  cal_status=CALSTAT_ED|CALSTAT_ES|CALSTAT_ER|CALSTAT_APPLY;
  return 1;
}

typedef struct {
  uint32_t magic,lo,hi;
  uint16_t count,status;
  __fp16 term[3][ANTENNA_POINTS][2];
  float delay;
  trace_t traces[TRACES_MAX];
  marker_t marker[MARKER_COUNT];
  int32_t selected;
  uint32_t checksum;
} antenna_slot_t;
_Static_assert(sizeof(antenna_slot_t)==6144,"antenna slot size");

#include "master_cal.inc"
#include "auto_cal.inc"

unsigned antenna_encode_slot(void *buffer)
{
  antenna_slot_t *r=buffer;
  r->magic=ANTENNA_SLOT_MAGIC;r->lo=dense_start;r->hi=dense_stop;
  r->count=antenna_dense_count;r->status=cal_status;r->delay=electrical_delay;
  memcpy(r->term,current_props.antenna_terms,sizeof current_props.antenna_terms);
  memcpy(r->term[2],tracking,sizeof tracking);
  memcpy(r->traces,trace,sizeof r->traces);memcpy(r->marker,dense_markers,sizeof dense_markers);
  r->selected=active_marker;r->checksum=reference_checksum(r,offsetof(antenna_slot_t,checksum));
  return sizeof *r;
}
int antenna_decode_slot(const void *buffer)
{
  const antenna_slot_t *r=buffer;
  int legacy=r->magic==OLD_ANTENNA_SLOT_MAGIC;
  if((!legacy && r->magic!=ANTENNA_SLOT_MAGIC) || r->checksum!=reference_checksum(r,offsetof(antenna_slot_t,checksum)) ||
     r->count<=SWEEP_POINTS || r->count>mode_point_limit() || r->lo<START_MIN || r->hi>mode_frequency_limit() ||
     r->lo>r->hi || (r->hi!=r->lo && r->hi-r->lo<r->count-1u) ||
     !isfinite(r->delay) || r->selected < -1 || r->selected>=(legacy?7:MARKER_COUNT))return 0;
  int t=-1;
  for(int i=0;i<TRACES_MAX;i++){
    if(r->traces[i].type>=TRC_COUNT || r->traces[i].channel>1 ||
       !isfinite(r->traces[i].refpos) || !(r->traces[i].scale>0) || !isfinite(r->traces[i].scale))return 0;
    if(r->traces[i].enabled){
      if(t>=0 || (instrument_mode==MODE_SWR && (r->traces[i].type!=TRC_SWR || r->traces[i].channel)))return 0;
      t=i;
    }
  }
  if(t<0)return 0;
  marker_t decoded[MARKER_COUNT];
  memcpy(decoded,r->marker,sizeof decoded);
  if(legacy)migrate_markers(decoded,7);
  for(int i=0;i<MARKER_COUNT;i++)if((unsigned)decoded[i].enabled>1 ||
    decoded[i].index<0 || decoded[i].index>=r->count)return 0;
  antenna_leave_dense();
  memcpy(trace,r->traces,sizeof r->traces);uistat.current_trace=t;
  set_grid(r->lo,r->hi,r->count);
  cal_status=r->status;electrical_delay=r->delay;active_marker=r->selected;
  memcpy(dense_markers,decoded,sizeof dense_markers);
  memcpy(current_props.antenna_terms,r->term,sizeof current_props.antenna_terms);
  memcpy(tracking,r->term[2],sizeof tracking);
  return 1;
}

static int ypixel(float v)
{
  if (isnan(v)) return MISSING;
  if (v*10>=axis_high) return TOP;
  if (v*10<=axis_low) return BOTTOM;
  return BOTTOM-(int)((v*10-axis_low)*(BOTTOM-TOP)/(axis_high-axis_low)+0.5f);
}

#define SMITH_RADIUS ((PANEL_HEIGHT-44-TOP)/2)
#define SMITH_X (W/2)
#define SMITH_Y (TOP+SMITH_RADIUS)
static int smith_coord(int i,int imag)
{
  if(i<0 || i>=live.count)return MISSING;
  float v=live.sample[i][imag];
  if(!isfinite(v))return MISSING;
  int origin=imag?SMITH_Y:SMITH_X;
  return origin+(int)(fmaxf(-2,fminf(2,v))*(imag?-SMITH_RADIUS:SMITH_RADIUS));
}
int smith_nearest(int x,int y)
{
  int best=-1,dist=INT32_MAX;
  for(int i=0;matches_grid() && i<live.count;i++){
    int dx=smith_coord(i,0)-x,dy=smith_coord(i,1)-y,d=dx*dx+dy*dy;
    if(d<dist){best=i;dist=d;}
  }
  return best;
}
int antenna_marker_x(int m) {if(instrument_mode==MODE_SMITH)return smith_coord(antenna_marker_bank()[m].index,0);return antenna_marker_bank()[m].index*(W-1)/(antenna_points()-1);}
int antenna_marker_y(int m) {if(!matches_grid())return MISSING;
  int i=antenna_marker_bank()[m].index;
  return instrument_mode==MODE_SMITH?smith_coord(i,1):ypixel(ratios[i]);}

static char sample_prefix(int m)
{
  const marker_t *marker=&antenna_marker_bank()[m];
  return marker->frequency==antenna_frequency(marker->index)?' ':'~';
}

void antenna_marker_readout(int m,char *out,unsigned len)
{
  if (m<0 || !antenna_marker_bank()[m].enabled) {snprintf(out,len,"Off");return;}
  float v=matches_grid()?ratios[antenna_marker_bank()[m].index]:NAN;
  if (isnan(v)) snprintf(out,len,"--");
  else if (!isfinite(v) || v>999) snprintf(out,len,S_INFINITY);
  else snprintf(out,len,sample_prefix(m)=='~'?"~%.2f":"%.2f",(double)v);
}

static void invalidate_rect(int x1,int y1,int x2,int y2)
{
  x1=limit(x1,0,(W-1))/TILE; x2=limit(x2,0,(W-1))/TILE;
  uint32_t mask=((1u<<(x2-x1+1))-1u)<<x1;
  for (int r=limit(y1,0,VIEW_HEIGHT-1)/TILE;r<=limit(y2,0,VIEW_HEIGHT-1)/TILE;r++) dirty[r]|=mask;
}

/* Q14, 4-tap Lanczos kernel. Each phase has unity DC gain. */
static const int16_t weights[][4] = {
  {0, 16384, 0, 0},
  {-306, 16348, 346, -4},
  {-570, 16238, 733, -17},
  {-795, 16059, 1159, -39},
  {-981, 15813, 1622, -70},
  {-1130, 15503, 2122, -111},
  {-1244, 15133, 2657, -162},
  {-1324, 14707, 3223, -222},
  {-1374, 14231, 3817, -290},
  {-1397, 13710, 4438, -367},
  {-1394, 13147, 5082, -451},
  {-1370, 12550, 5745, -541},
  {-1327, 11922, 6424, -635},
  {-1268, 11270, 7114, -732},
  {-1196, 10599, 7812, -831},
  {-1114, 9912, 8515, -929},
  {-1024, 9216, 9216, -1024},
  {-929, 8515, 9912, -1114},
  {-831, 7812, 10599, -1196},
  {-732, 7114, 11270, -1268},
  {-635, 6423, 11923, -1327},
  {-541, 5745, 12550, -1370},
  {-451, 5082, 13147, -1394},
  {-367, 4439, 13709, -1397},
  {-290, 3817, 14231, -1374},
  {-222, 3223, 14707, -1324},
  {-162, 2657, 15133, -1244},
  {-111, 2122, 15503, -1130},
  {-70, 1622, 15813, -981},
  {-39, 1158, 16060, -795},
  {-17, 732, 16239, -570},
  {-4, 347, 16347, -306},
  {0, 0, 16384, 0},
};

/* Rounded length of a segment one column wide: 16 * sqrt(1 + dy*dy).
 * At dy >= 16 the rounded result is exactly 16 * dy. */
static unsigned ref_segment_length(int dy)
{
  static const uint8_t length[]={16,23,36,51,66,82,97,113,129,145,161,177,193,209,225,241};
  return dy<16 ? length[dy] : (unsigned)dy*16;
}

static unsigned next_ref_phase(unsigned phase,int previous,int y)
{
  if(previous<0 || y<0)return 0;
  return (phase+ref_segment_length(abs(y-previous)))%DOT_PERIOD;
}

static void prepare_curve(int layer,const capture_t *c,int show)
{
  /* Calculate at most two physical endpoints per pixel without a sweep-sized stack array. */
  uint32_t lo=antenna_frequency(0), hi=antenna_frequency(antenna_points()-1);

  int prev_old=MISSING,prev_new=MISSING;
  unsigned phase=0,old_phase=0;
  for (int x=0;x<W;x++) {
    int y=MISSING;
    uint32_t f=lo+(uint64_t)(hi-lo)*x/(W-1);
    if (show && f>=c->start && f<=c->stop) {
      unsigned q=c->stop==c->start ? x*(c->count-1)*256/(W-1) :
        ((uint64_t)(f-c->start)*(c->count-1)*256+(c->stop-c->start)/2)/(c->stop-c->start);
      unsigned i=q>>8, frac=q&255;
      if(instrument_mode!=MODE_SWR){
        float a=layer?scalar(c,i):ratios[i],b=a;
        if(i+1<c->count)b=layer?scalar(c,i+1):ratios[i+1];
        float t=frac/256.0f;
        if(antenna_sinc)t=t*t*(3-2*t);
        y=ypixel(a+(b-a)*t);
      }else if (!frac || i+1>=c->count) y=ypixel(ratio(c->sample[i][0],c->sample[i][1]));
      else if (antenna_sinc && i && i+2<c->count) {
        float re=0,im=0;
        const int16_t *k=weights[(frac+4)/8];
        for (int j=0;j<4;j++) {
          re+=k[j]*c->sample[i+j-1][0];im+=k[j]*c->sample[i+j-1][1];
        }
        y=ypixel(ratio(re/16384,im/16384));
      } else {
        int a=ypixel(ratio(c->sample[i][0],c->sample[i][1])), b=ypixel(ratio(c->sample[i+1][0],c->sample[i+1][1]));
        if (a>=0 && b>=0) y=a+((b-a)*(int)frac)/256;
      }
    }
    int old=curve[layer][x];
    int phase_changed=0;
    if(layer){
      if(x%TILE==0)ref_tile_phase[layer-1][x/TILE]=phase;
      phase=next_ref_phase(phase,prev_new,y);
      old_phase=next_ref_phase(old_phase,prev_old,old);
      phase_changed=phase!=old_phase;
    }
    if (!redraw && (y!=old || prev_old!=prev_new || phase_changed)) {
      int a=VIEW_HEIGHT,b=0;
      int ys[]={old,y,prev_old,prev_new};
      for (int j=0;j<4;j++) if (ys[j]>=0) {if (ys[j]<a)a=ys[j];if (ys[j]>b)b=ys[j];}
      if (a<=b) invalidate_rect(x-1,a-1,x+1,b+1);
    }
    curve[layer][x]=y;prev_old=old;prev_new=y;
  }
}

/* Up to nine long rows (Smith header and eight markers). Axis labels,
 * titles and status strings fit in 20 bytes each, including the NUL. */
enum { LABEL_COUNT=36, LABEL_SIZE=44 };
typedef struct { int16_t x,y; uint16_t color; uint8_t large,length; uint16_t offset; } label_t;
static label_t labels[LABEL_COUNT];
static char label_text[LABEL_COUNT*20+(MARKER_COUNT+1)*(LABEL_SIZE-20)];
static unsigned label_end;
static unsigned label_count;
static int tick_x[9], tick_count;
typedef struct { int16_t x,y,tag_x,tag_y; uint8_t selected, visible, automatic; } flag_t;
static flag_t flags[MARKER_COUNT];

static const MWCFONT *const label_fonts[]={&font_08x15,&font_12x24,&font_10x20};

static void label(int x,int y,uint16_t color,int large,const char *str)
{
  if (label_count>=sizeof labels/sizeof labels[0]) return;
  unsigned length=strnlen(str,LABEL_SIZE-1);
  if(label_end+length+1>sizeof label_text)return;
  label_t *l=&labels[label_count++];
  unsigned offset=label_end;
  /* Keep following offsets stable when PAUSED blinks or a number changes. */
  label_end+=length<20?20:LABEL_SIZE;
  /* Prior labels only write below offset. At an unchanged offset the old
   * bytes are still valid. Otherwise use the stored width to erase them. */
  if(l->x==x && l->y==y && l->color==color && l->large==large &&
     l->offset==offset && l->length==length && !memcmp(label_text+offset,str,length))return;
  if(l->length)invalidate_rect(l->x,l->y,l->x+l->length*label_fonts[l->large]->maxwidth,l->y+24);
  l->x=x;l->y=y;l->color=color;l->large=large;l->length=length;l->offset=offset;
  memcpy(label_text+offset,str,length);
  label_text[offset+length]=0;
  if(length)invalidate_rect(x,y,x+length*label_fonts[large]->maxwidth,y+24);
}

static int endpoint_digits(uint32_t f)
{
  return f%1000?6:f%1000000?3:0;
}

static void mhz(char *buf,unsigned len,uint32_t hz,int digits)
{
  unsigned div=1;
  for (int j=digits;j<6;j++) div*=10;
  unsigned rounded=(hz+div/2)/div;
  unsigned unit=1000000/div;
  if (!digits) snprintf(buf,len,"%u",rounded);
  else snprintf(buf,len,"%u.%0*u",rounded/unit,digits,rounded%unit);
  if (digits) group_readout(buf,len);
}

/* Align on the MHz decimal and keep the last Hz digit visible. */
void bold_mhz(unsigned hz,int right,int y,uint16_t color)
{
  char text[20];
  mhz(text,sizeof text,hz,6);
  int x=right-86;
  menu_text_at("MHz",x+10,y+30,color,BACK,36);
  for(int i=strlen(text)-1;i>=0;i--){
    char c=text[i];
    x-=c==' '?10:c=='.'?24:46;
    if(c!=' ')meter_digit(c,x,y,color,BACK);
  }
}

enum { TABLE_X=606, TABLE_ROW=20 };
static int table_bottom;
static void prepare_labels(int hide_paused)
{
  char buf[64],freq[24],value[20];
  label_count=label_end=0;
  table_bottom=TOP;

  if(instrument_mode!=MODE_SWR)label(184,11,MUTED,0,instrument_mode==MODE_SMITH?"S11":instrument_mode==MODE_VNA?"S21":"TX1");
  uint32_t start=antenna_frequency(0), stop=antenna_frequency(antenna_points()-1),span=stop-start;
  const char *band=start==1000000 && stop==30000000?"HF":"Custom";
  for(unsigned i=0;i<HAM_BAND_COUNT;i++)
    if(start==sweep_bands[i].lo && stop==sweep_bands[i].hi)band=sweep_bands[i].name;
  snprintf(buf,sizeof buf,"%s   %d pts",band,antenna_points());
  label(235,11,INK,0,instrument_mode==MODE_CW?"":buf);
  const char *status=instrument_mode>=MODE_CW?(sweep_enabled?"OUTPUT ON":"OUTPUT OFF"):(sweep_enabled?"RUNNING":"PAUSED");
  int large_status=config.light_theme==THEME_LIGHT && instrument_mode<MODE_CW;
  int status_x=SWEEP_BUTTON_X-8-(int)strlen(status)*(large_status?12:8);
  label(status_x,large_status?6:11,instrument_mode>=MODE_CW?INK:(sweep_enabled?STATUS_GREEN:WARNING_RED),large_status,(ui_mode || hide_paused)?"":status);
  for(int s=0;instrument_mode==MODE_SWR && s<2;s++) {
    snprintf(buf,sizeof buf,"- %c%s",'A'+s,refs[s].sweep.calibration!=cal_status?"*":"");
    label(REF_LEGEND_X+s*REF_LEGEND_SPACING,11,antenna_ref_visible(s)?ref_colors[refs[s].color]:0x8410,
          0,instrument_mode==MODE_SWR && refs[s].sweep.count?buf:"");
  }
  if(instrument_mode==MODE_CW)goto finish_labels;
  int corrected=cal_status&CALSTAT_APPLY, interpolated=cal_status&CALSTAT_INTERPOLATED;
  if(cal_source==CAL_SOURCE_MASTER)strcpy(buf,"CAL MASTER");
  else if(cal_source)snprintf(buf,sizeof buf,"CAL %d%s",cal_source-1,interpolated?" INT":"");
  label(cal_source==CAL_SOURCE_MASTER?451:456,11,!corrected?WARNING_RED:interpolated?GOLD:STATUS_GREEN,0,
        !corrected?"UNCAL":cal_source?buf:interpolated?"CAL INT":"CAL");

  if(instrument_mode==MODE_SMITH){
    int r=SMITH_RADIUS;
    label(SMITH_X-r-72,SMITH_Y-(7),MUTED,0,"0  SHORT");
    label(SMITH_X+r+8,SMITH_Y-(7),MUTED,0,"OPEN");
    label(SMITH_X-r/3-8,SMITH_Y+3,INK,0,"25");
    label(SMITH_X-8,SMITH_Y+3,INK,0,"50");
    label(SMITH_X+r/3-12,SMITH_Y+3,INK,0,"100");
    label(8,TOP+4,MUTED,0,"R, X (" S_OHM ")");
    for(int sign=-1;sign<=1;sign+=2){
      int y=SMITH_Y-sign*4*r/5-7;
      label(SMITH_X-3*r/5-40,y,MUTED,0,sign>0?"+j25":"-j25");
      label(SMITH_X+3*r/5+8,y,MUTED,0,sign>0?"+j100":"-j100");
      label(SMITH_X+22,SMITH_Y-sign*(r-8)-7,MUTED,0,sign>0?"+j50":"-j50");
    }
    for(int end=0;end<2;end++){
      mhz(freq,sizeof freq,end?stop:start,6);
      label(end?W-150:5,BOTTOM+2,MUTED,0,freq);
    }
    goto footer;
  }
  if(instrument_mode!=MODE_SWR)label(542,11,GOLD,0,zero_active()?"ZERO":mode_unit());
  unsigned step=1;
  while (span/step>70) step*=10;
  if(span/step>35) step*=10;
  else if(span/step>14) step*=5;
  else if(span/step>7) step*=2;
  prepare_bands(start,stop);
  tick_count=0;
  uint32_t f=start;
  int last_end=-1;
  for(int k=0;k<9;k++) {
    int x;
    if (f>stop || (!span && k)) break;
    x=span?(uint64_t)(f-start)*(W-1)/span:0;
    int precision=step>=1000000?0:step>=100000?1:step>=10000?2:step>=1000?3:step>=100?4:step>=10?5:6;
    /* Keep off-grid endpoints exact without an empty Hz group. */
    if (f>=1000000000u && f%1000000==0) precision=0;
    else if ((f==start || f==stop) && f%step) precision=endpoint_digits(f);
    mhz(freq,sizeof freq,f,precision);
    int width=strlen(freq)*8, tx=limit(x-width/2,0,W-width);
    if (tx>last_end && (f==stop || !span || (x<730 || !k))) {
      label(tx,BOTTOM+2,MUTED,0,freq);tick_x[tick_count++]=x;last_end=tx+width+2;
    }
    if(f==stop) break;
    uint32_t next=(f/step+1)*step;
    f=next>stop?stop:next;
  }
  int divisions=(axis_high-axis_low)%4==0?4:3;
  for(int k=0;k<=divisions;k++){
    int v=axis_low+(axis_high-axis_low)*(divisions-k)/divisions;
    snprintf(buf,sizeof buf,"%.1f",v/10.0);
    label(3,limit(TOP+k*(BOTTOM-TOP)/divisions-7,TOP+1,BOTTOM-15),MUTED,0,buf);
  }
footer:
  if(marker_table && !antenna_tags_hidden){
    int y=TOP+5;
    for(int m=0;m<MARKER_COUNT;m++){
      marker_t *p=&antenna_marker_bank()[m];
      if(!p->enabled)continue;
      if(y==TOP+5){
        snprintf(buf,sizeof buf,"ID      MHz%8s",mode_unit());
        label(TABLE_X,y,MUTED,2,buf);
      }
      unsigned khz=(p->frequency+500)/1000;
      antenna_marker_readout(m,value,sizeof value);
      snprintf(buf,sizeof buf,"M%d%5u.%03u%8s",m+1,khz/1000,khz%1000,value);
      y+=TABLE_ROW;
      table_bottom=y+TABLE_ROW;
      label(TABLE_X,y,antenna_marker_colors[m],2,buf);
    }
  }
  if(active_marker>=0 && antenna_marker_bank()[active_marker].enabled) {
    int i=antenna_marker_bank()[active_marker].index;
    antenna_marker_readout(active_marker,value,sizeof value);
    mhz(freq,sizeof freq,antenna_marker_bank()[active_marker].frequency,6);
    snprintf(buf,sizeof buf,"M%d  %s MHz   %s %s%s",active_marker+1,freq,value,mode_unit(),
      i==0 || i==antenna_points()-1?"  EDGE":"");
    if(instrument_mode==MODE_SMITH && matches_grid()){
      float z[2]={live.sample[i][0],live.sample[i][1]},r,x;
      reflection_impedance(z,&r,&x);
      if(isfinite(r) && isfinite(x))snprintf(buf,sizeof buf,"M%d  %s MHz %c%.1f %+.1fj " S_OHM,active_marker+1,freq,sample_prefix(active_marker),r,x);
      else snprintf(buf,sizeof buf,"M%d  %s MHz %cOpen",active_marker+1,freq,sample_prefix(active_marker));
    }
    label(5,MARKER_READOUT_Y,antenna_marker_colors[active_marker],1,buf);
  }
  label(FREQUENCY_LABEL_X,BOTTOM+21,MUTED,0,"Frequency (MHz)");
finish_labels: ;
  unsigned saved=label_count;
  while(label_count<LABEL_COUNT && label_end<sizeof label_text)label(0,0,0,0,"");
  label_count=saved;
}

static void prepare_flags(void)
{
  for(int m=0;m<MARKER_COUNT;m++) {
    int y=antenna_marker_bank()[m].enabled?antenna_marker_y(m):MISSING,x=antenna_marker_x(m);
    flag_t next={0};
    if(!antenna_tags_hidden && antenna_marker_bank()[m].enabled && y>=TOP) {
      next.x=x;next.y=y;next.tag_x=limit(x-10,0,W-22);
      int top=next.tag_x+22>TABLE_X?table_bottom:TOP, bottom=BOTTOM-16;
      int ty=limit(y-22,top,bottom);
      for(int attempt=0;attempt<17;attempt++) {
        int shift=((attempt+1)/2)*18*(attempt%2?-1:1);
        int yy=ty+shift;
        if(yy<top || yy>bottom) continue;
        int ok=1;
        for(int j=0;j<m;j++) if(flags[j].visible &&
            abs(next.tag_x-flags[j].tag_x)<24 && abs(yy-flags[j].tag_y)<17) ok=0;
        if(ok){ty=yy;break;}
      }
      next.tag_y=ty;next.selected=m==active_marker;next.visible=1;next.automatic=antenna_marker_is_auto(m);
    }
    flag_t *old=&flags[m];
    if(memcmp(old,&next,sizeof next)){
      if(old->visible) invalidate_rect(old->tag_x,TOP,old->tag_x+22,BOTTOM);
      if(next.visible) invalidate_rect(next.tag_x,TOP,next.tag_x+22,BOTTOM);
      *old=next;
    }
  }
}

static int ox,oy,tw;
static void box(int x,int y,int w,int h,int color)
{
  int left=x>ox?x:ox, right=x+w<ox+tw?x+w:ox+tw;
  int top=y>oy?y:oy, bottom=y+h<oy+TILE?y+h:oy+TILE;
  for(int j=top;j<bottom;j++)
    for(int i=left;i<right;i++) lcd_buffer[(j-oy)*tw+i-ox]=color;
}

static void text_at(int x,int y,const char *s,const MWCFONT *font,uint16_t color,uint16_t paper)
{
  if(y>=oy+TILE || y+font->height<=oy) return;
  for(;*s && x<ox+tw;s++,x+=font->maxwidth){
    if(x+font->maxwidth<=ox)continue;

    for(int j=limit(oy-y,0,font->height); j<font->height && y+j<oy+TILE;j++){
      MWIMAGEBITS bits=font_row(font,*s,j);
      for(int i=limit(ox-x,0,font->maxwidth);i<font->maxwidth && x+i<ox+tw;i++)
        lcd_buffer[(y+j-oy)*tw+x+i-ox]=(bits&(0x8000>>i))?color:paper;
    }
  }
}

int antenna_pick_marker(int x,int y)
{
  for(int m=0;m<MARKER_COUNT;m++){
    const flag_t *f=&flags[m];
    if(f->visible && x>=f->tag_x-2 && x<=f->tag_x+23 &&
        y>=f->tag_y-2 && y<=f->tag_y+17) return m;
  }
  /* Labels win when two samples are close together. */
  int best=-1,distance=24*24;
  for(int m=0;m<MARKER_COUNT;m++)if(flags[m].visible){
    int dx=x-flags[m].x,dy=y-flags[m].y,d=dx*dx+dy*dy;
    if(d<distance){distance=d;best=m;}
  }
  return best;
}

static void draw_reference_column(int x,int previous,int y,unsigned phase,uint16_t color)
{
  if(previous<0 || previous==y){
    if(phase<DOT_INK && y>=oy && y<oy+TILE)lcd_buffer[(y-oy)*tw+x-ox]=color;
    return;
  }
  int rise=abs(y-previous), direction=y>previous ? 1 : -1;
  int first=direction>0 ? oy-previous : previous-(oy+TILE-1);
  int last=direction>0 ? oy+TILE-1-previous : previous-oy;
  if(first<1)first=1;  /* The previous column already owns the starting pixel. */
  if(last>rise)last=rise;
  unsigned length=ref_segment_length(rise);
  for(int step=first;step<=last;step++){
    unsigned remaining=((rise-step)*length+rise/2)/rise;
    if((phase-remaining)%DOT_PERIOD<DOT_INK){
      int row=previous+direction*step;
      lcd_buffer[(row-oy)*tw+x-ox]=color;
    }
  }
}

/* Smith paths are parametric in sweep order; X can reverse between samples. */
static unsigned smith_vertices;
static void dirty_smith_segment(int x,int y,int X,int Y)
{
  invalidate_rect((x<X?x:X)-1,(y<Y?y:Y)-1,(x>X?x:X)+1,(y>Y?y:Y)+1);
}
static void prepare_smith(void)
{
  unsigned old_count=smith_vertices;
  int old_x=0,old_y=0,last_x=0,last_y=0;
  smith_vertices=0;
  if(!matches_grid()){if(old_count)redraw=1;return;}
  unsigned count=antenna_sinc?2*live.count-1:live.count;
  if(count!=old_count)redraw=1;
  for(unsigned v=0;v<count;v++){
    unsigned i=antenna_sinc?(v+1)/2:v;
    int xy[2];
    for(int k=0;k<2;k++){
      int b=smith_coord(i,k);
      xy[k]=b;
      if(antenna_sinc && (v&1)){
        int a=smith_coord(i-1,k);
        int prev=smith_coord(i>1?i-2:i-1,k),next=smith_coord(i+1<live.count?i+1:i,k);
        xy[k]=a==MISSING || b==MISSING?MISSING:limit((9*(a+b)-prev-next)/16,a<b?a:b,a>b?a:b);
      }
    }
    int x=geometry.smith[v][0],y=geometry.smith[v][1];
    if(v && !redraw && (x!=xy[0] || y!=xy[1] || old_x!=last_x || old_y!=last_y)){
      dirty_smith_segment(old_x,old_y,x,y);
      dirty_smith_segment(last_x,last_y,xy[0],xy[1]);
    }
    old_x=x;old_y=y;last_x=xy[0];last_y=xy[1];
    geometry.smith[v][0]=last_x;geometry.smith[v][1]=last_y;
  }
  smith_vertices=count;
}
/* The LCD transfer occupies the first tile. Use the rest of its buffer for
 * inclusive grid spans shared by every dirty tile in the current strip. */
enum { SMITH_ROW_WORDS=1+2*20 };
_Static_assert(TILE*TILE+TILE*SMITH_ROW_WORDS<=sizeof lcd_buffer/sizeof *lcd_buffer,"Smith strip fits");
static uint16_t *smith_row(int y){return lcd_buffer+TILE*TILE+y*SMITH_ROW_WORDS;}

static int floor_root(unsigned n)
{
  unsigned root=0;
  for(unsigned bit=1u<<16;bit;bit>>=2){
    unsigned trial=root+bit;
    root>>=1;
    if(n>=trial){n-=trial;root+=bit;}
  }
  return root;
}

static void smith_span(uint16_t *row,int left,int right,int edge)
{
  if(left< -edge)left=-edge;
  if(right>edge)right=edge;
  if(left>right)return;
  row[++row[0]]=SMITH_X+left;
  row[++row[0]]=SMITH_X+right;
}

static void circle_row(uint16_t *row,int center,int dy,int radius,int edge)
{
  int outer=radius*radius+radius-dy*dy;
  if(outer<0)return;
  int inner=outer-2*radius;
  int a=inner>0?1+floor_root(inner-1):0,b=floor_root(outer);
  smith_span(row,center-b,center-a,edge);
  smith_span(row,center+a,center+b,edge);
}

static void prepare_smith_strip(int r,int center_y)
{
  for(int line=0;line<TILE;line++){
    uint16_t *row=smith_row(line);
    row[0]=0;
    int v=oy+line-center_y,outer=r*r+r-v*v;
    if(outer<0)continue;
    int edge=floor_root(outer);
    if(!v){smith_span(row,-r,r,r);continue;}
    circle_row(row,0,v,r,edge);
    for(int j=1;j<=4;j*=2){
      int a=r*j/2,b=r*2/(j+2);
      circle_row(row,r-b,v,b,edge);
      circle_row(row,r,v+a,a,edge);
      circle_row(row,r,v-a,a,edge);
    }
  }
}
#include "trace_view.inc"

static void draw_smith_tile(void)
{
  for(int y=0;y<TILE;y++){
    const uint16_t *row=smith_row(y);
    for(int i=1;i<row[0];i+=2){
      int left=row[i]>ox?row[i]:ox;
      int right=row[i+1]<ox+tw?row[i+1]:ox+tw-1;
      for(int x=left;x<=right;x++)lcd_buffer[y*tw+x-ox]=0x4aeb;
    }
  }
  for(unsigned i=1;i<smith_vertices;i++){
    int x=geometry.smith[i-1][0],y=geometry.smith[i-1][1];
    int X=geometry.smith[i][0],Y=geometry.smith[i][1];
    if(x==MISSING || X==MISSING || y==MISSING || Y==MISSING)continue;
    if((x<ox-1 && X<ox-1)||(x>=ox+tw && X>=ox+tw)||
       (y<oy-1 && Y<oy-1)||(y>=oy+TILE && Y>=oy+TILE))continue;
    int dx=abs(X-x),dy=-abs(Y-y),e=dx+dy;
    int sx=x<X?1:-1,sy=y<Y?1:-1;
    for(;;){
      if(y>=TOP && y<=BOTTOM)box(x,y,antenna_thin?1:2,antenna_thin?1:2,GOLD);
      if(x==X && y==Y)break;
      int twice=2*e;
      if(twice>=dy){e+=dy;x+=sx;}
      if(twice<=dx){e+=dx;y+=sy;}
    }
  }
}
/* Draw the compact table below the traces. Keep axes and controls above. */
static void draw_labels(int table)
{
  for(unsigned i=0;i<label_count;i++){
    const label_t *l=&labels[i];
    if((l->large==2)==table)
      text_at(l->x,l->y,label_text+l->offset,label_fonts[l->large],l->color,BACK);
  }
}

static void draw_tile(int has_markers)
{
  for(int i=0;i<tw*TILE;i++)lcd_buffer[i]=BACK;
  if(instrument_mode<MODE_CW && oy<=BOTTOM && oy+TILE>TOP){
    if(instrument_mode!=MODE_SMITH){
    for(unsigned k=0;k<visible_bands;k++){
      const band_span_t *span=&band_pixels[k];
      if(span->left<ox+tw && span->right>=ox)
        box(span->left,TOP,span->right-span->left+1,BOTTOM-TOP+1,0x21c9);
    }
    for(int k=0;k<tick_count;k++){
      box(tick_x[k],TOP,1,BOTTOM-TOP+1,0x428b);
      if(k) box((tick_x[k]+tick_x[k-1])/2,TOP,1,BOTTOM-TOP+1,0x21a7);
    }
    int halves=(axis_high-axis_low)%4==0?8:6;
    for(int k=0;k<=halves;k++)box(ox,TOP+(BOTTOM-TOP)*k/halves,tw,1,k%2?0x21a7:0x4aeb);
    /* Labels sit below the upper scale value and behind every trace. */
    if(oy<=TOP+32 && oy+TILE>TOP+18){
      for(unsigned k=0;k<visible_bands;k++){
        const band_span_t *span=&band_pixels[k];
        if(span->width && span->label_x<ox+tw && span->label_x+span->width>ox)
          text_at(span->label_x,TOP+18,sweep_bands[span->index].name,&font_08x15,
                  INK,0x21c9);
      }
    }
    }
    if(ox+tw>TABLE_X && oy<table_bottom)draw_labels(1);
    if(instrument_mode==MODE_SMITH)draw_smith_tile();
    else for(int pass=0;pass<3;pass++){
      int layer=(pass+1)%3;
      if(layer && (instrument_mode==MODE_SWR?!antenna_ref_visible(layer-1):layer!=1 || !mode_ref_matches() || zero_active()))continue;
      uint16_t color=layer?ref_colors[refs[layer-1].color]:GOLD;
      unsigned phase=layer?ref_tile_phase[layer-1][ox/TILE]:0;
      for(int x=ox;x<ox+tw;x++){
        int y=curve[layer][x],prev=x?curve[layer][x-1]:MISSING;
        if(layer){
          phase=next_ref_phase(phase,prev,y);
          if(y>=0)draw_reference_column(x,prev,y,phase,color);
          continue;
        }
        if(y<0)continue;
        if(prev<0)prev=y;
        int top=y<prev?y:prev,bottom=y>prev?y:prev;
        if(!antenna_thin && bottom<BOTTOM)bottom++;
        box(x,top,1,bottom-top+1,color);
        if(y==TOP && x%16<3)box(x,TOP,1,4,color);
      }
    }
    for(int m=0;m<MARKER_COUNT;m++){
      flag_t *f=&flags[m];if(!f->visible)continue;
      uint16_t c=antenna_marker_colors[m];
      int top=f->tag_y<f->y?f->tag_y:f->y;
      if(f->x<TABLE_X || top>=table_bottom)
        box(f->x,top,1,abs(f->y-f->tag_y)+1,c);
      box(f->tag_x,f->tag_y,22,16,f->selected?INK:c);
      uint16_t paper=f->automatic?BACK:c;
      box(f->tag_x+1,f->tag_y+1,20,14,paper);
      char id[]={'M',(char)('1'+m),0};
      text_at(f->tag_x+3,f->tag_y,id,&font_08x15,f->automatic?c:BACK,paper);
    }
  }
  if(instrument_mode<MODE_CW && !ui_mode && oy+TILE>VIEW_HEIGHT-28){
    if (has_markers) {
      box(TAG_BUTTON_X,VIEW_HEIGHT-27,TAG_BUTTON_WIDTH,25,0x21c7);
      text_at(TAG_BUTTON_X+8,VIEW_HEIGHT-22,antenna_tags_hidden?"Show tags":"Hide tags",&font_08x15,INK,0x21c7);
    }
    box(W-92,VIEW_HEIGHT-27,88,25,0x21c7);
    text_at(W-78,VIEW_HEIGHT-22,"Markers",&font_08x15,INK,0x21c7);
  }
  if(oy<32 && ox<BATTERY_X+52 && ox+tw>BATTERY_X+10){
    int x=BATTERY_X+10;
    unsigned level=vbat2bati(vbat);
    uint16_t fill=level<=25?WARNING_RED:level==50?0xfca0:STATUS_GREEN;
    uint16_t outline=vbat && !level?fill:MUTED;
    box(x,9,38,18,outline);
    box(x+2,11,34,14,BACK);
    box(x+38,14,3,8,outline);
    if(vbat)box(x+3,12,32*level/100,12,fill);
    else text_at(x+15,10,"?",&font_08x15,MUTED,BACK);
  }
  if(!ui_mode && oy<SWEEP_BUTTON_HEIGHT && ox+tw>SWEEP_BUTTON_X){
    uint16_t fill=sweep_enabled?0x21c7:0x238b;
    box(SWEEP_BUTTON_X,3,SWEEP_BUTTON_WIDTH,30,MUTED);
    box(SWEEP_BUTTON_X+1,4,SWEEP_BUTTON_WIDTH-2,28,fill);
    draw_sweep_icon(SWEEP_BUTTON_X+SWEEP_BUTTON_WIDTH/2,18,9,sweep_enabled,box);
  }
  draw_labels(0);
  nt35510_bulk(ox,oy,tw,TILE);
}

extern uint32_t HAL_GetTick(void);
uint32_t full_redraw_ms,partial_redraw_ms;
void antenna_draw(void)
{
  if(ui_mode>1 || antenna_panel_open())return;
  static marker_t old_markers[MARKER_COUNT];
  static int old_active=-2,old_running=-1;
  static uint8_t old_tags_hidden;
  static int old_battery=-2;
  int level=vbat?vbat2bati(vbat):-1;
  int tags_changed = old_tags_hidden != antenna_tags_hidden;
  int width=ui_mode?PLOT_RIGHT_OPEN:W;
  uint32_t started=HAL_GetTick();
  static uint32_t pause_started;
  if(old_running>0 && !sweep_enabled)pause_started=started;
  int hide_paused=!sweep_enabled && instrument_mode<MODE_CW && !ui_mode && (started-pause_started)%1000u>=600u;
  int running_state=sweep_enabled-hide_paused;
  if(level==old_battery && !tags_changed && !redraw && !data_changed && width==last_width && active_marker==old_active &&
      running_state==old_running && !memcmp(old_markers,antenna_marker_bank(),sizeof old_markers))return;
  if(old_battery!=level)invalidate_rect(BATTERY_X+10,9,BATTERY_X+51,27);
  old_battery=level;
  if((old_running>0)!=sweep_enabled)invalidate_rect(SWEEP_BUTTON_X,0,W-1,SWEEP_BUTTON_HEIGHT);
  static uint8_t old_has_markers;
  int has_markers=antenna_has_markers();
  if(tags_changed || has_markers!=old_has_markers) invalidate_rect(TAG_BUTTON_X,VIEW_HEIGHT-27,TAG_BUTTON_X+TAG_BUTTON_WIDTH-1,VIEW_HEIGHT-1);
  old_has_markers=has_markers;
  old_tags_hidden=antenna_tags_hidden;
  old_active=active_marker;old_running=running_state;
  memcpy(old_markers,antenna_marker_bank(),sizeof old_markers);
  if(last_width!=width){antenna_invalidate();last_width=width;}
  if(data_changed || redraw){
    int scale=antenna_scale;
    if(!scale){
      float highest=2;
      for(int i=0;matches_grid() && i<live.count;i++)
        if(isfinite(ratios[i]) && ratios[i]>highest) highest=ratios[i];
      scale=highest<=2?2:highest<=4?4:highest<=10?10:20;
    }
    int lo=antenna_scale?antenna_low:10, hi=antenna_scale?antenna_high:scale*10;
    if(instrument_mode==MODE_VNA){
      lo=phase_view()?-1800:zero_active()?-400:-800;
      hi=phase_view()?1800:zero_active()?400:200;
    }
    if(axis_low!=lo || axis_high!=hi){axis_low=lo;axis_high=hi;redraw=1;}
    if(instrument_mode==MODE_SMITH)prepare_smith();
    else if(instrument_mode<MODE_CW){
      prepare_curve(0,&live,matches_grid());
      if(instrument_mode==MODE_SWR)
        for(int s=0;s<2;s++)prepare_curve(s+1,&refs[s].sweep,antenna_ref_visible(s));
      else if(mode_ref_matches())prepare_curve(1,&baseline->sweep,!zero_active());
    }
    data_changed=0;
  }
  prepare_labels(hide_paused);
  prepare_flags();
  int title_dirty=redraw || ((dirty[0]|dirty[1])&63);
  for(int row=0;row*TILE<VIEW_HEIGHT;row++){
    uint32_t mask=redraw?~0u:dirty[row];
    oy=row*TILE;
    if(mask && instrument_mode==MODE_SMITH && oy<=BOTTOM && oy+TILE>TOP)prepare_smith_strip(SMITH_RADIUS,SMITH_Y);
    for(int col=0;col<COLS && col*TILE<width;col++) if(mask&(1u<<col)){
      ox=col*TILE;tw=width-ox<TILE?width-ox:TILE;
      draw_tile(has_markers);
    }
    dirty[row]=0;
  }
  if(redraw && instrument_mode==MODE_CW){
    menu_text_at("Frequency",40,126,INK,BACK,32);
    bold_mhz(antenna_frequency(0),width-30,186,GOLD);
  }
  if(title_dirty){
    static const char *const names[]={"SWR Analyzer","Smith Chart","Transmission",NULL,"Signal source"};
    /* Native outline size avoids rounding small stems at 26 px. */
    menu_text(names[instrument_mode],6,1,INK,BACK);
  }
  if(!ui_mode){
    if(redraw)full_redraw_ms=HAL_GetTick()-started;
    else partial_redraw_ms=HAL_GetTick()-started;
  }
  redraw=0;
}

#include "session.inc"

/* Select in place from internal flash. Never recall a slot here: recall
 * also replaces the operator's sweep, trace settings and markers. */
uint8_t cal_source;
typedef struct {
  const properties_t *normal;
  const antenna_slot_t *dense;
  unsigned lo,span,n,status;
} cal_grid_t;

static unsigned source_hz(const cal_grid_t *g,unsigned i)
{
  return g->normal?g->normal->_frequencies[i]:g->lo+(uint64_t)g->span*i/(g->n-1);
}

static float source_component(const cal_grid_t *g,int k,unsigned i,int part)
{
  return g->normal?g->normal->_cal_data[k][i][part]:g->dense->term[k][i][part];
}

static int load_grid(int slot,cal_grid_t *g,unsigned lo,unsigned hi)
{
  const antenna_slot_t *r=cal_slot_address(slot);
  if(!r)return 0;
  if(r->magic==ANTENNA_SLOT_MAGIC || r->magic==OLD_ANTENNA_SLOT_MAGIC){
    if(instrument_mode==MODE_VNA || r->count<=SWEEP_POINTS || r->count>ANTENNA_POINTS ||
       r->lo<START_MIN || r->hi>STOP_MAX || r->hi<r->lo ||
       r->checksum!=reference_checksum(r,offsetof(antenna_slot_t,checksum)))return 0;
    *g=(cal_grid_t){NULL,r,r->lo,r->hi-r->lo,r->count,r->status};
  }else{
    const properties_t *p=caldata_ref(slot);
    if(!p)return 0;
    unsigned n=p->_sweep_points,lo=p->_frequencies[0];
    *g=(cal_grid_t){p,NULL,lo,p->_frequencies[n-1]-lo,n,p->_cal_status};
  }
  if(g->lo>lo || g->lo+g->span<hi)return 0;
  unsigned terms=CALSTAT_ED|CALSTAT_ES|CALSTAT_ER;
  unsigned standards=7;
  if(instrument_mode==MODE_VNA){terms|=CALSTAT_EX|CALSTAT_ET;standards=31;}
  unsigned saved=(g->status&CAL_STANDARD_MASK)>>CAL_STANDARD_SHIFT;
  if((g->status&terms)!=terms || (saved && (saved&standards)!=standards) ||
     (g->status&CALSTAT_INTERPOLATED))return 0;
  /* A constant-frequency calibration is valid only at its own frequency. */
  if(g->span){
    if(g->span<g->n-1)return 0;
    if(g->normal)for(unsigned i=1;i<g->n;i++)
      if(source_hz(g,i)<=source_hz(g,i-1))return 0;
  }
  for(int k=0;k<(instrument_mode==MODE_VNA?5:3);k++)
    for(unsigned i=0;i<g->n;i++)for(int part=0;part<2;part++){
      float v=source_component(g,k,i,part);
      if(!isfinite(v) || (antenna_dense_count && fabsf(v)>65504))return 0;
    }
  return 1;
}

/* -1 searches all slots. A nonnegative request is the USB cal in command.
 * Rank actual grid matches first, then mean spacing, then lowest slot ID. */
int cal_select(int requested)
{
  if(instrument_mode>=MODE_CW)return 0;
  unsigned n=antenna_points(),lo=antenna_frequency(0),hi=antenna_frequency(n-1);
  int slot=-1,exact=0;
  cal_grid_t best={0},g;
  for(int id=0;id<SAVEAREA_MAX;id++){
    if(requested>=0 && id!=requested)continue;
    if(!load_grid(id,&g,lo,hi))continue;
    int match=g.n==n;
    for(unsigned i=0;match && i<n;i++)match=source_hz(&g,i)==antenna_frequency(i);
    if(!match && slot>=0 && (uint64_t)g.span*(best.n-1)>=(uint64_t)best.span*(g.n-1))continue;
    best=g;slot=id;exact=match;
    if(match)break;
  }
  if(slot<0)return 0;
  ensure_edit_config();
  cal_forget_age();
  unsigned j=0;
  for(unsigned i=0;i<n;i++){
    unsigned hz=antenna_frequency(i);
    if(exact)j=i;
    else while(j+1<best.n && source_hz(&best,j+1)<=hz)j++;
    unsigned a=source_hz(&best,j);
    float t=hz==a?0:(float)(hz-a)/(source_hz(&best,j+1)-a);
    for(int k=0;k<(antenna_dense_count?3:5);k++)for(int part=0;part<2;part++){
      float v;
      if(k>=3 && instrument_mode!=MODE_VNA)v=k==ETERM_ET && !part;
      else{
        v=source_component(&best,k,j,part);
        if(t)v=(1-t)*v+t*source_component(&best,k,j+1,part);
      }
      if(antenna_dense_count)term_at(k,i)[part]=v;
      else current_props._cal_data[k][i][part]=v;
    }
  }
  unsigned status=best.status;
  if(instrument_mode!=MODE_VNA)
    status&=~(CALSTAT_ET|CALSTAT_EX|(24u<<CAL_STANDARD_SHIFT));
  cal_status=status|CALSTAT_APPLY|(exact?0:CALSTAT_INTERPOLATED);
  cal_source=slot+1;
  antenna_invalidate();
  return 1;
}

void cal_grid_changed(void)
{
  cal_status=0;
  cal_source=0;
  cal_forget_age();
  if(cal_auto_interpolate==AUTO_CAL_MASTER && instrument_mode<=MODE_SMITH)
    master_load();
  else if(cal_auto_interpolate)cal_select(-1);
}

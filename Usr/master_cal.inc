/* Full-span one-port calibration. CAL1 is shared with tools/master_cal.py.
 * A tagged Hz value marks the first point above a hardware transition.
 * No active terms change until the entire file and checksum pass. */
#include "fatfs.h"
extern FRESULT trace_mount(void);
extern void trace_unmount(void);
extern FIL fil;
typedef struct {uint32_t hz; master_terms_t v;} master_record_t;
enum { MASTER_BLOCK=2048 };
_Static_assert(sizeof(master_record_t)==16,"master file layout");
_Static_assert(MASTER_BLOCK+ANTENNA_POINTS*sizeof(master_terms_t)<=sizeof lcd_buffer,
               "master scratch size");

#define MASTER_PATH "FILE/MASTER.CAL"
#define MASTER_BACKUP "FILE/MCAL.BAK"
#define MASTER_WORK "FILE/MCAL1.TMP"
#define MASTER_PAIR "FILE/MCAL2.TMP"

static uint32_t master_hash(uint32_t hash,const void *data,unsigned n)
{
  const uint8_t *p=data;
  while(n--)hash=(hash^*p++)*16777619u;
  return hash;
}

static int master_read(master_terms_t *out)
{
  uint32_t header[4],hash=2166136261u;
  UINT bytes;
  if(f_read(&fil,header,16,&bytes) || bytes!=16 || header[0]!=0x314c4143 ||
     header[1]<2 || header[1]>300000 || header[2] || f_size(&fil)!=16+16*header[1])return 0;
  unsigned i=0,n=antenna_points();
  master_record_t prev={0};
  for(unsigned left=header[1];left;){
    unsigned count=left>MASTER_BLOCK/16?MASTER_BLOCK/16:left;
    master_record_t *r=(void*)lcd_buffer;
    if(f_read(&fil,r,count*16,&bytes) || bytes!=count*16)return 0;
    hash=master_hash(hash,r,bytes);
    for(unsigned j=0;j<count;j++,r++){
      unsigned jump=r->hz&1;
      r->hz&=~1u;
      if(r->hz<=prev.hz || r->hz>STOP_MAX || (!prev.hz && r->hz!=START_MIN) ||
         (jump && r->hz-prev.hz!=1000) || !valid_terms(r->v))return 0;
      while(i<n && antenna_frequency(i)<=r->hz){
        unsigned hz=antenna_frequency(i);
        float a=jump?0:(r->hz-hz)/(float)(r->hz-prev.hz);
        for(int k=0;k<3;k++)for(int p=0;p<2;p++)
          out[i][k][p]=a*prev.v[k][p]+(1-a)*r->v[k][p];
        if(!out[i][2][0] && !out[i][2][1])return 0;
        i++;
      }
      prev=*r;
    }
    left-=count;
  }
  return i==n && prev.hz==STOP_MAX && hash==header[3];
}

static int master_verify(const char *path,master_terms_t *out)
{
  FRESULT err=f_open(&fil,path,FA_READ);
  if(err==FR_NO_FILE && !strcmp(path,MASTER_PATH))err=f_open(&fil,MASTER_BACKUP,FA_READ);
  if(err)return 0;
  int ok=master_read(out);
  return !f_close(&fil) && ok;
}

#define MASTER_OUT ((master_terms_t*)((uint8_t*)lcd_buffer+MASTER_BLOCK))
static void master_apply(master_terms_t *out)
{
  ensure_edit_config();
  cal_forget_age();
  for(unsigned i=0;i<antenna_points();i++)for(int k=0;k<3;k++)for(int p=0;p<2;p++){
    if(antenna_dense_count)term_at(k,i)[p]=out[i][k][p];
    else current_props._cal_data[k][i][p]=out[i][k][p];
  }
  cal_status=CALSTAT_ED|CALSTAT_ES|CALSTAT_ER|CALSTAT_APPLY|CALSTAT_INTERPOLATED|
             (7u<<CAL_STANDARD_SHIFT);
  cal_source=CAL_SOURCE_MASTER;
  antenna_invalidate();
}

int master_load(void)
{
  if(instrument_mode>MODE_SMITH)return 0;
  int ok=!trace_mount() && master_verify(MASTER_PATH,MASTER_OUT);
  trace_unmount();
  if(ok)master_apply(MASTER_OUT);
  return ok;
}

#ifndef NANOVNA_CAL_STORAGE_READONLY
extern void trace_batch_begin(void);
extern int trace_batch_end(void);
extern int master_cancel(void);
extern int master_probe_matches(const float z[2]);

/* The extra 1 kHz pair across each switch prevents interpolation across
 * different RF paths. The low bit tags the upper side on disk only. */
static unsigned master_next(unsigned f)
{
  static const uint16_t switches[]={1,8,200,260,360,560,920,1200,1680,2400,2800,3920,5040};
  if(f&1)f-=1001;
  else for(unsigned i=0;i<sizeof switches/sizeof *switches;i++)
    if(f==switches[i]*500000u)return f+1001;
  return f+(f<1000000?10000:f<30000000?250000:f<300000000?2000000:
            f<1000000000?5000000:1000000);
}

static int master_write(const void *data,UINT len)
{
  UINT n;
  return !f_write(&fil,data,len,&n) && n==len;
}

/* Alternate scratch files. Preserve the input for a retry of this step.
 * OPEN and SHORT are raw half-precision pairs. LOAD produces solved CAL1 records. */
static int master_stream(unsigned step,FIL *input)
{
  static uint32_t prior;
  uint32_t hash=2166136261u,check=hash,header[4]={0x314c4143,2204,0,0};
  if(step==2 && !master_write(header,16))return 0;
  unsigned count=0;
  for(unsigned f=START_MIN;f<=STOP_MAX;f=master_next(f)){
    master_record_t rec;
    UINT bytes,len=step*4;
    void *data=(uint8_t*)&rec+8;
    if(master_cancel())return -1;
    if(step){
      if(f_read(input,data,len,&bytes) || bytes!=len)return 0;
      check=master_hash(check,data,len);
    }
    float v[2];
    master_sample(f&~1u,v);
    if(f==1000000 && !master_probe_matches(v))return -2;
    if(!isfinite(v[0]) || !isfinite(v[1]))return 0;
    __fp16 *p=rec.v[step==2?0:step+1];
    p[0]=v[0];p[1]=v[1];
    len+=4;
    if(step==2){
      rec.hz=f;
      if(!solve_half(rec.v,f&~1u))return 0;
      data=&rec;
      len=16;
    }
    hash=master_hash(hash,data,len);
    if(!master_write(data,len))return 0;
    if(!(count&7))nt35510_fill(50+count/4,320,2,10,0x67d2);
    count++;
  }
  if(count!=header[1] || (step && check!=prior))return 0;
  if(step!=2){prior=hash;return 1;}
  header[3]=hash;
  if(f_close(&fil) || f_open(&fil,MASTER_WORK,FA_WRITE))return 0;
  return master_write(header,16);
}

static int master_replace(void)
{
  if(!master_verify(MASTER_WORK,MASTER_OUT))return 0;
  /* Recover from interruption after promotion, before backup cleanup. */
  if(!f_open(&fil,MASTER_PATH,FA_READ)){
    if(f_close(&fil))return 0;
    f_unlink(MASTER_BACKUP);
  }
  FRESULT err=f_rename(MASTER_PATH,MASTER_BACKUP);
  if(err && err!=FR_NO_FILE)return 0;
  if(f_rename(MASTER_WORK,MASTER_PATH)){
    f_rename(MASTER_BACKUP,MASTER_PATH);
    return 0;
  }
  f_unlink(MASTER_BACKUP);
  f_unlink(MASTER_PAIR);
  return 1;
}

void master_discard(void)
{
  if(!trace_mount()){
    f_unlink(MASTER_WORK);
    f_unlink(MASTER_PAIR);
  }
  trace_unmount();
}

int master_generate(unsigned step)
{
  FIL input;
  int ok=0;
  if(!trace_mount()){
    if(!step || !f_open(&input,step==1?MASTER_WORK:MASTER_PAIR,FA_READ)){
      if(!f_open(&fil,step==1?MASTER_PAIR:MASTER_WORK,FA_CREATE_ALWAYS|FA_WRITE)){
        trace_batch_begin();
        ok=master_stream(step,&input);
        if(f_close(&fil))ok=0;
        if(!trace_batch_end())ok=0;
      }
      if(step && f_close(&input))ok=0;
      if(ok==1 && step==2)ok=master_replace();
    }
  }
  trace_unmount();
  if(ok==1 && step==2)master_apply(MASTER_OUT);
  return ok;
}
#endif

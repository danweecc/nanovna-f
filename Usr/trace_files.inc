/* Only the trace directory is exposed. CLI and UI serialize via mutex. */
extern FRESULT trace_mount(void);
extern void trace_unmount(void);
extern FIL fil;
static char trace_line[128];

int trace_space(unsigned *available,unsigned *total)
{
  FATFS *fs;
  DWORD clusters;
  FRESULT r=trace_mount();
  if(!r)r=f_getfree(USERPath,&clusters,&fs);
  if(!r){
    *available=clusters*fs->csize*512u;
    *total=(fs->n_fatent-2)*fs->csize*512u;
  }
  trace_unmount();
  return r;
}

static int trace_emit(const char *line,int usb)
{
  if(usb){console_printf("%s",line);return 1;}
#ifndef NANOVNA_CAL_STORAGE_READONLY
  UINT n,len=strlen(line);
  return !f_write(&fil,line,len,&n) && n==len;
#else
  return 0;
#endif
}

static int trace_export(int usb)
{
  unsigned count=antenna_points();
  int vna=instrument_mode==MODE_VNA;
  if(usb)console_printf("%s %u\r\n",vna?"CSV":"S1P",count);
  if(!trace_emit(vna?"Hz,S21_real,S21_imag\r\n":"!File created by NanoVNA-F\r\n# HZ S RI R 50\r\n",usb))return 0;
  for(unsigned i=0;i<count;i++){
    float s[2];
    antenna_read_sample(i,s);
    if(!isfinite(s[0]) || !isfinite(s[1]))return 0;
    snprintf(trace_line,sizeof trace_line,vna?"%u,%.7g,%.7g\r\n":"%10u %9.6f %9.6f\r\n",
             antenna_frequency(i),s[0],s[1]);
    if(!trace_emit(trace_line,usb))return 0;
  }
  return 1;
}

static int trace_ready(void)
{
  return instrument_mode<=MODE_VNA && antenna_ref_action_ready(0,REF_CAPTURE);
}

const char *trace_save(void)
{
#ifdef NANOVNA_CAL_STORAGE_READONLY
  return "Read only";
#else
  static char path[24];
  int vna=instrument_mode==MODE_VNA;
  if(!trace_ready())
    return "Wait for a complete sweep";
  if(trace_mount()){trace_unmount();return "Storage unavailable";}
  FRESULT r=FR_EXIST;
  for(unsigned i=1;r==FR_EXIST && i<=9999;i++){
    snprintf(path,sizeof path,"FILE/TR%04u.%s",i,vna?"CSV":"S1P");
    r=f_open(&fil,path,FA_WRITE|FA_CREATE_NEW);
  }
  int ok=0;
  if(!r){
    extern void trace_batch_begin(void);
    extern int trace_batch_end(void);
    trace_batch_begin();
    ok=trace_export(0);
    if(f_close(&fil))ok=0;
    if(!trace_batch_end())ok=0;
    if(!ok)f_unlink(path);
  }
  trace_unmount();
  return ok?path:"Trace save failed";
#endif
}

static int trace_name(const char *s)
{
  unsigned i=0;
  while(i<8 && ((s[i]>='A' && s[i]<='Z') || (s[i]>='0' && s[i]<='9') ||
                 s[i]=='_' || s[i]=='-'))i++;
  return i && (!strcmp(s+i,".S1P") || !strcmp(s+i,".CSV"));
}

char trace_names[TRACE_PAGE][13];

/* Share the USB filter. Stop at one extra entry to enable NEXT. */
static int trace_list(int skip,int *found)
{
  DIR dir;
  FILINFO info;
  FRESULT r=f_opendir(&dir,"FILE");
  if(!r){
    while(!(r=f_readdir(&dir,&info)) && info.fname[0]){
      if(info.fattrib&(AM_DIR|AM_SYS|AM_HID) || !trace_name(info.fname))continue;
      if(!found)console_printf("%s %u\r\n",info.fname,(unsigned)info.fsize);
      else if(strchr(info.fname,'.')[1]==(instrument_mode==MODE_VNA?'C':'S') && skip--<=0){
        if((*found)++==TRACE_PAGE)break;
        strcpy(trace_names[*found-1],info.fname);
      }
    }
    if(f_closedir(&dir))return FR_DISK_ERR;
  }
  return r;
}

int trace_page(unsigned skip)
{
  memset(trace_names,0,sizeof trace_names);
  int found=0;
  FRESULT r=trace_mount();
  if(!r)r=trace_list(skip,&found);
  trace_unmount();
  return r?-1:found;
}

/* Accept the two formats written by trace_export. Keep exponent parsing
 * bounded even for a damaged or externally edited file. */
static char *trace_number(char *p,__fp16 *out)
{
  while(*p==' ')p++;
  char *start=p;
  if(*p=='-' || *p=='+')p++;
  if(!isdigit((unsigned char)*p))return NULL;
  while(isdigit((unsigned char)*p))p++;
  if(*p=='.'){
    p++;
    while(isdigit((unsigned char)*p))p++;
  }
  if(*p=='e' || *p=='E'){
    p++;
    if(*p=='-' || *p=='+')p++;
    char *digits=p;
    while(isdigit((unsigned char)*p))p++;
    if(p==digits || p-digits>2)return NULL;
  }
  double value=my_atof(start);
  if(!isfinite(value) || fabs(value)>65504)return NULL;
  *out=value;
  return p;
}

static int read_trace(void)
{
  int vna=instrument_mode==MODE_VNA;
  unsigned n=0;
  /* Geometry is disposable until the next live redraw. */
  uint32_t *hz=(void *)antenna_sector_buffer();
  if(!f_gets(trace_line,sizeof trace_line,&fil))return 0;
  if(!vna && trace_line[0]=='!' && !f_gets(trace_line,sizeof trace_line,&fil))return 0;
  if(strcmp(trace_line,vna?"Hz,S21_real,S21_imag\n":"# HZ S RI R 50\n"))return 0;
  while(f_gets(trace_line,sizeof trace_line,&fil)){
    if(n>=(vna?SWEEP_POINTS:ANTENNA_POINTS))return 0;
    char *p=trace_line;
    while(*p==' ')p++;
    char *start=p;
    while(isdigit((unsigned char)*p))p++;
    char sep=vna?',':' ';
    if(*p!=sep)return 0;
    *p++=0;
    hz[n]=parse_hz(start);
    if(hz[n]<START_MIN || hz[n]>STOP_MAX || (n && hz[n]<hz[n-1]))return 0;
    p=trace_number(p,&saved_view.sample[n][0]);
    if(!p || *p++!=sep)return 0;
    p=trace_number(p,&saved_view.sample[n][1]);
    if(!p || *p!='\n')return 0;
    n++;
  }
  if(n<2 || !f_eof(&fil) || f_error(&fil))return 0;
  for(unsigned i=1;i+1<n;i++)
    if(hz[i]!=hz[0]+(uint64_t)(hz[n-1]-hz[0])*i/(n-1))return 0;
  saved_view.start=hz[0];saved_view.stop=hz[n-1];
  saved_view.count=n;
  view_cursor=0;
  view_selected=0;
  return 1;
}

int trace_load(const char *name)
{
  saved_view.count=0;
  if(!trace_name(name))return 0;
  char path[20];
  snprintf(path,sizeof path,"FILE/%s",name);
  if(!trace_mount() && !f_open(&fil,path,FA_READ)){
    int ok=read_trace();
    if(f_close(&fil) || !ok)saved_view.count=0;
  }
  trace_unmount();
  return saved_view.count;
}

static int trace_get(const char *path)
{
  FRESULT r=f_open(&fil,path,FA_READ);
  if(!r){
    UINT n;
    unsigned char bytes[48];
    unsigned hash=2166136261u;
    console_printf("bytes %u\r\n",(unsigned)f_size(&fil));
    while(!(r=f_read(&fil,bytes,sizeof bytes,&n)) && n){
      static const char hex[]="0123456789abcdef";
      for(unsigned i=0;i<n;i++){
        hash=(hash^bytes[i])*16777619u;
        trace_line[i*2]=hex[bytes[i]>>4];
        trace_line[i*2+1]=hex[bytes[i]&15];
      }
      trace_line[2*n]=0;
      console_printf("%s\r\n",trace_line);
    }
    if(f_close(&fil))return FR_DISK_ERR;
    if(!r)console_printf("fnv1a %08x\r\n",hash);
  }
  return r;
}

/* Read-only probe of FAT metadata. Never expose arbitrary flash addresses. */
static void trace_probe(void)
{
  extern unsigned flash_method;
  extern SPI_HandleTypeDef hspi1;
  extern int W25QXX_Read(uint8_t *,uint32_t,uint16_t);
  extern uint16_t W25QXX_ReadID(void);
  static const unsigned sectors[]={0,2,129,256,288,32767};
  uint8_t b[16];
  trace_mount();
  for(unsigned mode=0;mode<2;mode++){
    if(mode){
      HAL_SPI_DeInit(&hspi1);
      hspi1.Init.CLKPolarity=SPI_POLARITY_LOW;
      hspi1.Init.CLKPhase=SPI_PHASE_1EDGE;
      HAL_SPI_Init(&hspi1);
    }
    console_printf("mode %u id %04x\r\n",mode?0:3,W25QXX_ReadID());
    for(flash_method=0;flash_method<3;flash_method++){
      for(unsigned i=0;i<sizeof sectors/sizeof *sectors;i++){
        unsigned sector=sectors[i];
        memset(b,0xa5,sizeof b);
        int ok=W25QXX_Read(b,sector*512,sizeof b);
        console_printf("%u %u %d %02x%02x%02x%02x %02x%02x%02x%02x\r\n",
          flash_method,sector,ok,b[0],b[1],b[2],b[3],b[4],b[5],b[6],b[7]);
      }
    }
  }
  flash_method=1;
  trace_unmount();
}

static void cmd_fs(BaseSequentialStream *chp,int argc,char **argv)
{
  (void)chp;
  int r=FR_INVALID_NAME;
  chMtxLock(&mutex);
  if(!argc || (argc==1 && !strcmp(argv[0],"info"))){
    unsigned avail,total;
    r=trace_space(&avail,&total);
    if(!r)console_printf("free %u total %u\r\n",avail,total);
  }else if(argc==1 && !strcmp(argv[0],"live")){
    r=trace_ready() && trace_export(1)?FR_OK:FR_NOT_READY;
  }else if(argc==1 && !strcmp(argv[0],"probe")){
    trace_probe();
    r=0;
  }else if(argc==1 && !strcmp(argv[0],"save")){
    const char *msg=trace_save();
    console_printf("%s %s\r\n",msg[0]=='F'?"OK":"ERR",msg);
    chMtxUnlock(&mutex);
    return;
  }else{
    r=trace_mount();
    if(!r){
      r=FR_INVALID_NAME;
      if(argc==1 && !strcmp(argv[0],"list"))r=trace_list(0,NULL);
      else if(argc==2 && trace_name(argv[1])){
        char path[20];
        snprintf(path,sizeof path,"FILE/%s",argv[1]);
        if(!strcmp(argv[0],"get"))r=trace_get(path);
#ifndef NANOVNA_CAL_STORAGE_READONLY
        if(!strcmp(argv[0],"delete")){
          FILINFO info;
          r=f_stat(path,&info);
          if(!r)r=info.fattrib&(AM_DIR|AM_SYS|AM_HID)?FR_DENIED:f_unlink(path);
        }
#endif
      }
    }
    trace_unmount();
  }
  chMtxUnlock(&mutex);
  if(r)console_printf("ERR %d\r\n",r);
  else console_printf("OK\r\n");
}
static const CLI_Command_Definition_t x_cmd_fs={
  "fs","fs info|list|save|live|get NAME|delete NAME\r\n",(shellcmd_t)cmd_fs,-1
};

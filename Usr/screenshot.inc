/* Called with the instrument mutex held. No display writes. */
static uint32_t screen_begin(unsigned width,unsigned height)
{
  uint32_t timing=FSMC_Bank1->BTCR[1];
  FSMC_Bank1->BTCR[1]=(timing&~0xff00u)|(18u<<8);
  lcd_capture_window(width,height);
  return timing;
}
static void screen_end(uint32_t timing)
{
  lcd_capture_window(VIEW_WIDTH,VIEW_HEIGHT);
  FSMC_Bank1->BTCR[1]=timing;
}

#ifndef NANOVNA_CAL_STORAGE_READONLY
/* A single fixed-Huffman DEFLATE block. Repeated RGB triples use distance
 * three, so no sliding window or scanline buffer is required. FatFs owns
 * lcd_buffer during batched writes. Reuse the idle trace text buffer. */
typedef struct { unsigned bits,n,used; int failed; } png_stream;
#define PNG_BUF ((uint8_t *)trace_line)
static int png_write(unsigned n)
{
  UINT written;
  return f_write(&fil,trace_line,n,&written)==FR_OK && written==n;
}
static void png_chunk(png_stream *p,const char *type)
{
  unsigned n=p->used,crc=~0u;
  uint32_t len=__REV(n);
  memcpy(PNG_BUF,&len,4);
  memcpy(PNG_BUF+4,type,4);
  for(unsigned i=4;i<n+8;i++){
    crc^=PNG_BUF[i];
    for(int j=0;j<8;j++)crc=(crc>>1)^((0u-(crc&1))&0xedb88320u);
  }
  crc=__REV(~crc);
  memcpy(PNG_BUF+n+8,&crc,4);
  if(!p->failed && !png_write(n+12))p->failed=1;
  p->used=0;
}
static void png_byte(png_stream *p,unsigned byte)
{
  PNG_BUF[8+p->used++]=byte;
  if(p->used==sizeof trace_line-12)png_chunk(p,"IDAT");
}
static void png_bits(png_stream *p,unsigned value,unsigned count)
{
  p->bits|=value<<p->n;
  p->n+=count;
  while(p->n>=8){
    png_byte(p,p->bits);
    p->n-=8;p->bits>>=8;
  }
}
static void png_symbol(png_stream *p,unsigned s)
{
  unsigned n=s<144?8:s<256?9:s<280?7:8;
  unsigned code=s<144?48+s:s<256?256+s:s<280?s-256:s-88;
  png_bits(p,__RBIT(code)>>(32-n),n);
}
static void png_repeat(png_stream *p,unsigned bytes)
{
  if(!bytes)return;
  unsigned v=bytes-3;
  if(bytes==258)png_symbol(p,285);
  else if(v<8)png_symbol(p,257+v);
  else{
    unsigned extra=29-__CLZ(v);
    png_symbol(p,257+4*extra+(v>>extra));
    png_bits(p,v&((1u<<extra)-1),extra);
  }
  png_bits(p,8,5); /* reversed distance code 2 */
}
static int png_image(unsigned width,unsigned height)
{
  png_stream p={0};
  memcpy(trace_line,"\211PNG\r\n\032\n",8);
  if(!png_write(8))return 0;
  uint32_t header[]={__REV(width),__REV(height),0x0208,0};
  memcpy(PNG_BUF+8,header,13);p.used=13;
  png_chunk(&p,"IHDR");
  png_byte(&p,0x78);png_byte(&p,1);
  png_bits(&p,3,3);
  unsigned a=1,b=0;
  for(unsigned y=0;y<height && !p.failed;y++){
    png_symbol(&p,0);b+=a; /* no filtering */
    unsigned prev=~0u,repeat=0;
    for(unsigned x=0;x<width;x++){
      unsigned c=get_point(x,y);
      unsigned r=c>>11,g=(c>>5)&63,bl=c&31;
      r=(r<<3)|(r>>2);g=(g<<2)|(g>>4);bl=(bl<<3)|(bl>>2);
      a+=r;b+=a;a+=g;b+=a;a+=bl;b+=a;
      if(c==prev && repeat<258){repeat+=3;continue;}
      png_repeat(&p,repeat);repeat=0;prev=c;
      png_symbol(&p,r);png_symbol(&p,g);png_symbol(&p,bl);
    }
    png_repeat(&p,repeat);
    a%=65521;b%=65521;
  }
  png_symbol(&p,256);
  if(p.n)png_byte(&p,p.bits);
  png_byte(&p,b>>8);png_byte(&p,b);png_byte(&p,a>>8);png_byte(&p,a);
  if(p.used)png_chunk(&p,"IDAT");
  png_chunk(&p,"IEND");
  return !p.failed;
}

int screenshot_save(void)
{
  char path[24];
  int ok=0;
  if(!trace_mount()){
    FRESULT r=f_mkdir("SCREEN");
    if(r==FR_OK || r==FR_EXIST){
      r=FR_EXIST;
      for(unsigned i=1;r==FR_EXIST && i<=9999;i++){
        snprintf(path,sizeof path,"SCREEN/SC%04u.PNG",i);
        r=f_open(&fil,path,FA_WRITE|FA_CREATE_NEW);
      }
      if(!r){
        extern void trace_batch_begin(void);
        extern int trace_batch_end(void);
        trace_batch_begin();
        uint32_t timing=screen_begin(VIEW_WIDTH,VIEW_HEIGHT);
        ok=png_image(VIEW_WIDTH,VIEW_HEIGHT);
        screen_end(timing);
        if(f_close(&fil))ok=0;
        if(!trace_batch_end())ok=0;
        if(!ok)f_unlink(path);
      }
    }
  }
  trace_unmount();
  return ok;
}
#endif

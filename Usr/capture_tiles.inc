/* capture tiles <previous sequence>, zero for a key frame. All binary fields
 * are little endian. The checksum covers record headers and payloads. */
extern uint32_t capture_dirty[VIEW_HEIGHT/32];
extern unsigned capture_sequence;
static unsigned tile_request,tile_base,tile_width;
static uint16_t palette[256];
static unsigned palette_count;
/* The panel task services capture only at input polling points, between
 * LCD transfers. CDC_Transmit_FS waits for completion before returning.
 * Only the palette and sequence state survive across frames. */
enum { TILE_PACKET_WORDS=3+256+1024 };
_Static_assert(sizeof lcd_buffer>=TILE_PACKET_WORDS*2+1024,"USB tile scratch");
#define tile_packet lcd_buffer
#define indices ((uint8_t *)(lcd_buffer+TILE_PACKET_WORDS))

static unsigned encode_tile(unsigned id,unsigned x,unsigned y)
{
  unsigned initial=palette_count,runs=0,previous=256,index=0;
  uint16_t *raw=tile_packet+3+256;
  int indexed=1;
  for(unsigned i=0;i<1024;i++){
    uint16_t color=get_point(x+i%32,y+i/32);
    raw[i]=color;
    if(!indexed)continue;
    if(index>=palette_count || palette[index]!=color){
      for(index=0;index<palette_count && palette[index]!=color;index++){}
      if(index==256){indexed=0;continue;}
      if(index==palette_count)palette[palette_count++]=color;
    }
    indices[i]=index;
    if(previous!=index)runs++;
    previous=index;
  }
  unsigned added=palette_count-initial;
  tile_packet[0]=id;
  tile_packet[1]=added;
  memcpy(tile_packet+3,palette+initial,added*2);
  uint8_t *dest=(uint8_t *)(tile_packet+3+added);
  unsigned bytes=0;
  if(!indexed){
    memmove(dest,raw,2048);
    bytes=2048;
  }else if(runs*2+8<1024){
    for(unsigned i=0;i<1024;){
      unsigned start=i++;
      while(i<1024 && i-start<256 && indices[i]==indices[start])i++;
      dest[bytes++]=i-start-1;
      dest[bytes++]=indices[start];
    }
  }else{
    memcpy(dest,indices,1024);
    bytes=1024;
  }
  tile_packet[2]=bytes;
  return 6+2*added+bytes;
}

static void stream_tiles(char *out)
{
  unsigned width=VIEW_WIDTH,height=VIEW_HEIGHT,cols=width/32;
  int key=!tile_base || tile_base!=capture_sequence || width!=tile_width;
  unsigned seq=capture_sequence+1;
  if(seq>0x7fffffffu){seq=1;key=1;}
  capture_sequence=seq;
  tile_width=0; /* Interrupted transfers require a fresh palette and frame. */
  if(key)palette_count=0;
  int len=snprintf(out,config_MAX_OUTPUT_SIZE,"TILES 1 %u %u %u %u\r\n",
                   width,height,seq,(unsigned)key);
  if(CDC_Transmit_FS((uint8_t *)out,len)!=USBD_OK)return;
  uint32_t timing=screen_begin(width,height),hash=2166136261u;
  for(unsigned row=0;row<height/32;row++){
    for(unsigned col=0;col<cols;col++){
      if(!key && !(capture_dirty[row]&(1u<<col)))continue;
      unsigned n=encode_tile(row*cols+col,col*32,row*32);
      uint8_t *data=(uint8_t *)tile_packet;
      for(unsigned i=0;i<n;i++)hash=(hash^data[i])*16777619u;
      if(CDC_Transmit_FS(data,n)!=USBD_OK)goto done;
    }
    capture_dirty[row]=0;
  }
  /* End record starts with the reserved tile id 65535. */
  tile_packet[0]=65535;
  memcpy(tile_packet+1,&hash,4);
  if(CDC_Transmit_FS((uint8_t *)tile_packet,6)==USBD_OK)tile_width=width;
done:
  screen_end(timing);
}

#undef indices
#undef tile_packet

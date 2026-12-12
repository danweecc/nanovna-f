#include "display_layout.h"
#include <stdlib.h>
/*-----------------------------------------------------------------------------/
 * Module       : nt35510.c
 * Create       : 2019-05-23
 * Copyright    : hamelec.taobao.com
 * Author       : huanglong
 * Brief        : NT35510
 TK043F1508, The is a 480(RGB)x800 dot-matrix TFT module.
/-----------------------------------------------------------------------------*/
#include "system.h"
#include "board.h"
#include "stm32f1xx.h"
#include "nt35510.h"
#include "cmsis_os.h"
#include "nanovna.h"
#include "Font.h"
#include "menu_font.h"
#include "meter_font.h"
#include <string.h>
#include "lcd_hw31_stock_init.h"

#define BANK1_LCD_C    ((uint32_t)0x60000000)    // Disp Reg  ADDR
#define BANK1_LCD_D    ((uint32_t)0x60020000)    // Disp Data ADDR

uint16_t lcd_buffer[4096] __attribute__((aligned(4)));
uint16_t lcd_reset_status, lcd_reset_format, lcd_active_format;
uint16_t lcd_stock_profile;

/* Match the two-read register access used by stock v1.0.5 panel detection.
 * Capture only during startup, before drawing begins; no runtime bus races. */
static uint16_t lcd_read_register(uint16_t command)
{
  volatile uint16_t *data = (volatile uint16_t *)BANK1_LCD_D;
  *(__IO uint16_t *)BANK1_LCD_C = command;
  (void)*data;  /* dummy read */
  return *data;
}

/*
=======================================
    延时函数
=======================================
*/
static void lcd_delay(int j)
{
  volatile uint16_t i;
  while (j--)
  {
    for(i=7200; i>0; i--);
  }
}

/*
=======================================
    LCD 复位
=======================================
*/
static void lcd_rst(void)
{
  LCD_RST_L();
  lcd_delay(10);
  LCD_RST_H();
  lcd_delay(10);
}

/*
=======================================
    写命令
=======================================
*/
void WriteComm(uint16_t cmd)
{
  *(__IO uint16_t *)(BANK1_LCD_C) = cmd;
}

/*
=======================================
    写数据
=======================================
*/
void WriteData(uint16_t dat)
{
  *(__IO uint16_t *)(BANK1_LCD_D) = dat;
}

uint8_t panel_portrait;
/* One bit per tile row/column. Capture reads never mark a display write. */
uint32_t capture_dirty[25];
unsigned capture_sequence;

void lcd_orientation(int portrait)
{
  if(panel_portrait==portrait)return;
  WriteComm(0x3600);
  WriteData(portrait?0x00:0x60);
  panel_portrait=portrait;
  memset(capture_dirty,0xff,sizeof capture_dirty);
}

/*
=======================================
    set_block
=======================================
*/
static void set_window(uint16_t xs, uint16_t xe, uint16_t ys, uint16_t ye)
{
  WriteComm(0x2a00);
  WriteData(xs>>8);
  WriteComm(0x2a01);
  WriteData(xs);

  WriteComm(0x2a02);
  WriteData(xe>>8);
  WriteComm(0x2a03);
  WriteData(xe);

  WriteComm(0x2b00);
  WriteData(ys>>8);
  WriteComm(0x2b01);
  WriteData(ys);

  WriteComm(0x2b02);
  WriteData(ye>>8);
  WriteComm(0x2b03);
  WriteData(ye);
}

/*
=======================================
    get_point
=======================================
*/
void lcd_capture_window(unsigned width,unsigned height)
{
  set_window(0,width-1,0,height-1);
}

/* HW3.1 NT35510 on a 16-bit bus. Address pixels explicitly so both
 * MADCTL orientations are read in visible row order. */
uint16_t get_point(uint16_t x,uint16_t y)
{
  WriteComm(0x2a00);WriteData(x>>8);
  WriteComm(0x2a01);WriteData(x&255);
  WriteComm(0x2b00);WriteData(y>>8);
  WriteComm(0x2b01);WriteData(y&255);
  uint16_t rg=lcd_read_register(0x2e00); /* dummy, then red and green */
  uint16_t blue=*(__IO uint16_t *)BANK1_LCD_D;
  return (rg&0xf800)|((rg&0xfc)<<3)|(blue>>11);
}

static void set_block(uint16_t xs,uint16_t xe,uint16_t ys,uint16_t ye)
{
  unsigned cols=panel_portrait?15:25,rows=panel_portrait?25:15;
  if(capture_sequence && xs/32<cols && ys/32<rows && xs<=xe && ys<=ye){
    unsigned end=xe/32<cols ? xe/32+1 : cols;
    uint32_t mask=((1u<<end)-1) & (~0u<<(xs/32));
    for(unsigned row=ys/32;row<=ye/32 && row<rows;row++)capture_dirty[row]|=mask;
  }
  set_window(xs,xe,ys,ye);
}

/* Translate application pixels only. LCD register writes use raw data. */
static uint16_t light_pixel(uint16_t c)
{
  if(config.light_theme >= THEME_SLATE){
    int amber = config.light_theme == THEME_AMBER;
    switch(c){
    case 0: case 0x10c4: return amber ? 0x1880 : 0x10e5;
    case 0xef7d: case 0xffff: return amber ? 0xff37 : 0xe7bf;
    case 0xb618: case 0xd69a: return amber ? 0xe5ec : 0xa5fc;
    case 0x21a7: case 0x428b: case 0x4aeb: return amber ? 0x52a3 : 0x434e;
    case 0x5a50: return amber ? 0x62ab : 0x6251;
    case 0x21c9: case 0x21c7: return amber ? 0x3981 : 0x222b;
    case 0x238b: case 0x45d0: return amber ? 0x8341 : 0x3451;
    case 0xfe8a: return amber ? 0xfe68 : 0x87bf;
    default: return c;
    }
  }
  switch(c){
  case 0: case 0x10c4:return 0xdeda; /* warm grey chart and panel */
  case 0xffff:case 0xef7d:return 0x1924;
  case 0xb618:case 0xd69a:return 0x39e7;
  case 0x21a7:return 0xbe17;
  case 0x428b:case 0x4aeb:return 0xb5d7;
  case 0x5b0d:return 0xbdf7;
  case 0xa554:return 0x632c;
  case 0xfe8a:return 0x51a0;
  case 0x5dff:return 0x022d; /* marker text and flags */
  case 0xfca0:return 0x69c0;
  case 0xb39f:return 0x518d;
  case 0x67d2:return 0x01e4;
  case 0xfc58:return 0x7909;
  case 0xff8b:return 0x5a40;
  case 0x43a9:return 0xbe58;
  case 0x5a50:return 0xe617;
  case 0x21c9:case 0x21c7:return 0xd698;
  case 0x238b:case 0x45d0:return 0x9dd8;
  default: return (c>>1)&0x7bef; /* Keep hue and deepen accent on paper. */
  }
}
static unsigned menu_glyph(unsigned char c)
{
  return c==S_INFINITY[0]?96:c==S_OHM[0]?95:c>=32 && c<=126 ? c-32 : '?'-32;
}

static int scaled(int v,int size){return (v*size+16)/32;}

int menu_width_at(const char *text,int size)
{
  int width=0;
  while(*text)width+=scaled(menu_width[menu_glyph(*text++)],size);
  return width;
}

int menu_text_width(const char *text){return menu_width_at(text,32);}

/* Accumulate signed edge crossings at two sample positions on each axis. */
static void menu_edge(int8_t *cross,int stride,int x,int y,int ex,int ey,int rows)
{
  int sign=1;
  if(y>ey){int t=y;y=ey;ey=t;t=x;x=ex;ex=t;sign=-1;}
  int height=ey-y;
  for(int row=y<0?0:y;row<ey && row<rows;row++){
    int numerator=2*x*height+(2*row+1-2*y)*(ex-x);
    int col=(numerator+height)/(2*height);
    if(col>=0 && col<stride)cross[row*stride+col]+=sign;
  }
}

static void glyph_pixels(int8_t *cross,unsigned w,int size,uint16_t fg,uint16_t bg)
{
  int stride=2*w+1;
  if(config.light_theme){fg=light_pixel(fg);bg=light_pixel(bg);}
  uint16_t half=((fg&0xf7de)>>1)+((bg&0xf7de)>>1);
  uint16_t ink[]={bg,((bg&0xf7de)>>1)+((half&0xf7de)>>1),half,
                  ((fg&0xf7de)>>1)+((half&0xf7de)>>1),fg};
  for(int row=0;row<size;row++){
    int a=0,b=0;
    int8_t *line=cross+2*row*stride;
    for(unsigned col=0;col<w;col++){
      a+=line[0];b+=line[stride];
      int coverage=(a!=0)+(b!=0);
      a+=line[1];b+=line[stride+1];
      WriteData(ink[coverage+(a!=0)+(b!=0)]);
      line+=2;
    }
  }
}

/* Native bold numerals, in two bands to fit the shared 8 KiB workspace. */
void meter_digit(char c,int x,int y,uint16_t fg,uint16_t bg)
{
  unsigned ch=c=='-'?0:c=='.'?1:c-'0'+2;
  int w=c=='.'?24:46,stride=2*w+1;
  if(ch>=12 || x<0 || x+w>VIEW_WIDTH || y<0 || y+64>VIEW_HEIGHT)return;
  _Static_assert(64*(2*46+1)<=sizeof lcd_buffer,"meter glyph band");
  int8_t *cross=(void *)lcd_buffer;
  set_block(x,x+w-1,y,y+63);
  WriteComm(0x2c00);
  for(int band=0;band<128;band+=64){
    memset(cross,0,64*stride);
    int first=1,px=0,py=0,sx=0,sy=0;
    for(unsigned i=meter_offset[ch];i<meter_offset[ch+1];i+=2){
      int nx=meter_outline[i]&127,ny=meter_outline[i+1]-band;
      if(first){sx=nx;sy=ny;}
      else menu_edge(cross,stride,px,py,nx,ny,64);
      first=meter_outline[i]>>7;
      if(first)menu_edge(cross,stride,nx,ny,sx,sy,64);
      px=nx;py=ny;
    }
    glyph_pixels(cross,w,32,fg,bg);
  }
}

void menu_text_at(const char *text,int x,int y,uint16_t fg,uint16_t bg,int size)
{
  while(*text){
    unsigned ch=menu_glyph(*text++), w=scaled(menu_width[ch],size);
    int stride=2*w+1;
    int8_t *cross=(void*)lcd_buffer;
    /* The outline generator bounds y to [0,32] before scaling. */
    unsigned bytes=2u*size*stride;
    if(bytes>sizeof lcd_buffer)return;
    memset(cross,0,bytes);
    int px=0,py=0,first=1,sx=0,sy=0,rawx=0,rawy=0;
    for(int i=menu_offset[ch];i<menu_offset[ch+1];){
      unsigned cmd=menu_outline[i++], v=cmd&127;
      int nx,ny;
      if(v==127){nx=menu_outline[i++];ny=menu_outline[i++];}
      else{nx=rawx+(int)(v/11)-5;ny=rawy+(int)(v%11)-5;}
      rawx=nx;rawy=ny;
      if(size>32){nx=scaled(nx,2*size);ny=scaled(ny,2*size);}
      else{nx=2*scaled(nx,size);ny=2*scaled(ny,size);}
      if(first){sx=nx;sy=ny;}else menu_edge(cross,stride,px,py,nx,ny,2*size);
      first=cmd>>7;
      if(first){menu_edge(cross,stride,nx,ny,sx,sy,2*size);rawx=rawy=0;}
      else{px=nx;py=ny;}
    }
    if(x<0 || x+(int)w>VIEW_WIDTH || y<0 || y+size>VIEW_HEIGHT)return;
    set_block(x,x+w-1,y,y+size-1);
    WriteComm(0x2c00);
    glyph_pixels(cross,w,size,fg,bg);
    x+=w;
  }
}

void menu_text(const char *text,int x,int y,uint16_t fg,uint16_t bg)
{
  menu_text_at(text,x,y,fg,bg,32);
}

void nt35510_fill(int x, int y, int w, int h, int color)
{
  if (w <= 0 || h <= 0) return;
  if(config.light_theme) color=light_pixel(color);
  int right = (int64_t)x + w > VIEW_WIDTH ? VIEW_WIDTH : (int64_t)x + w;
  int bottom = (int64_t)y + h > VIEW_HEIGHT ? VIEW_HEIGHT : (int64_t)y + h;
  if (x < 0) x = 0;
  if (y < 0) y = 0;
  if (right <= x || bottom <= y) return;
  set_block(x, right - 1, y, bottom - 1);
  WriteComm(0x2c00);
  for (int i = 0; i < (right-x)*(bottom-y); i++)
    *(__IO uint16_t *)BANK1_LCD_D = color;
}

void nt35510_pixel(int16_t x, int16_t y, uint16_t color)
{
  nt35510_fill(x, y, 1, 1, color);
}

void nt35510_line(int16_t x, int16_t y, int16_t end_x, int16_t end_y, uint16_t color)
{
  int dx = abs(end_x - x), dy = -abs(end_y - y);
  int sx = x < end_x ? 1 : -1, sy = y < end_y ? 1 : -1;
  int error = dx + dy;
  for (;;) {
    nt35510_pixel(x, y, color);
    if (x == end_x && y == end_y) return;
    int twice = 2 * error;
    if (twice >= dy) { error += dy; x += sx; }
    if (twice <= dx) { error += dx; y += sy; }
  }
}

/*
=======================================
    LCD 初始化
=======================================
*/
typedef struct __attribute__((packed)) { uint16_t reg; uint8_t value; } lcd_setting_t;
static void write_registers(const lcd_setting_t *pairs,unsigned count)
{
  for(unsigned i=0;i<count;i++){
    WriteComm(pairs[i].reg);
    WriteData(pairs[i].value);
  }
}

void nt35510_init(void)
{
  lcd_rst();

  lcd_reset_status = lcd_read_register(0x000a);
  lcd_reset_format = lcd_read_register(0x3a00);

  /* Use the stock sequence only for the signature measured on this unit. */
  lcd_stock_profile = lcd_reset_status == 0 && lcd_reset_format == 7;
  if (lcd_stock_profile) {
    const uint8_t *p=lcd_hw31_stock_init;
    while(p<lcd_hw31_stock_init+sizeof lcd_hw31_stock_init){
      unsigned n=p[0], reg=(p[1]<<8)|p[2];
      p+=3;
      unsigned banks=n&0x80 ? 6 : 1;
      n&=0x7f;
      for(unsigned bank=0;bank<banks;bank++)
        for(unsigned i=0;i<n;i++){WriteComm(reg+256*bank+i);WriteData(p[i]);}
      p+=n;
    }
    WriteComm(0x1100);
    HAL_Delay(120);
    WriteComm(0x2900);
    HAL_Delay(120);
    lcd_active_format = lcd_read_register(0x3a00);
    nt35510_fill(0, 0, 800, 480, BLACK);
    return;
  }

  static const lcd_setting_t panel_power[] = {
    {0xf000,0x0055},
    {0xf001,0x00aa},
    {0xf002,0x0052},
    {0xf003,0x0008},
    {0xf004,0x0001},
    {0xbc01,0x0086},
    {0xbc02,0x006a},
    {0xbd01,0x0086},
    {0xbd02,0x006a},
    {0xbe01,0x0067},
  };
  write_registers(panel_power,sizeof panel_power/sizeof panel_power[0]);

  /* All six fallback-panel gamma banks use the same 52 register values. */
  static const uint8_t gamma[] = {0, 93, 0, 107, 0, 132, 0, 156, 0, 177, 0, 217, 0, 253, 1, 56, 1, 104, 1, 185, 1, 251, 2, 99, 2, 185, 2, 187, 3, 3, 3, 70, 3, 105, 3, 143, 3, 164, 3, 185, 3, 199, 3, 201, 3, 203, 3, 203, 3, 203, 3, 204};
  for (int bank=0; bank<6; bank++){
    for (unsigned i=0; i<sizeof gamma; i++){
      WriteComm(0xd100+bank*256+i);
      WriteData(gamma[i]);
    }
  }

  static const lcd_setting_t panel_setup[] = {
  {0xba00,0x0024},
  {0xba01,0x0024},
  {0xba02,0x0024},

  {0xb900,0x0024},
  {0xb901,0x0024},
  {0xb902,0x0024},

  // LV2 Page
  {0xf000,0x0055},
  {0xf001,0x00aa},
  {0xf002,0x0052},
  {0xf003,0x0008},
  {0xf004,0x0000},

  // Display control
  {0xb100,0x00cc},
  // Inversion mode
  {0xbc00,0x0005},
  {0xbc01,0x0005},
  {0xbc02,0x0005},
  // Source EQ control
  {0xb800,0x0001},
  {0xb801,0x0003},
  {0xb802,0x0003},
  {0xb803,0x0003},
  // VGMN/VGSN
  {0xbd02,0x0007},
  {0xbd03,0x0031},
  // VCOM
  {0xbe02,0x0007},
  {0xbe03,0x0031},
  // VGH
  {0xbf02,0x0007},
  {0xbf03,0x0031},

  {0xff00,0x00aa},
  {0xff01,0x0055},
  {0xff02,0x0025},
  {0xff03,0x0001},

  {0xf304,0x0011},
  {0xf306,0x0010},
  {0xf308,0x0000},

  {0x3500,0x0000},  // Tearing effect mode set & on

  {0x3A00,0x0055},  // COLMOD Interface pixel format 16bit
  {0x3600,0x0060},  // MADCTL Memory data access control RGB-BGR Order

  {0x2a00,0x0000},  // Column address set Start 0
  {0x2a01,0x0000},
  {0x2a02,0x0003},  // Column address set End
  {0x2a03,0x001f},

  {0x2b00,0x0000},  // Row address set Start 0
  {0x2b01,0x0000},
  {0x2b02,0x0001},  // Row address set End
  {0x2b03,0x00df},

  };
  write_registers(panel_setup,sizeof panel_setup/sizeof panel_setup[0]);

  WriteComm(0x1100);                    // Sleep out & booster on
  lcd_delay(50);

  WriteComm(0x2900);                    // Display on
  lcd_delay(50);

  lcd_active_format = lcd_read_register(0x3a00);

  nt35510_fill(0, 0, 800, 480, BLACK);

  // Add Logo
  // nt35510_fill();
}

/*
=======================================
    画一个像素点
=======================================
*/
void nt35510_pixel_x2(int x, int y, int color)
{
  if(config.light_theme)color=light_pixel(color);
  int i;

  set_block(x*2, x*2+1, y*2, y*2+1);  // 扩展为2倍
  WriteComm(0x2c00);    // RAMWR

  for (i=0; i<4; i++)
  {
    *(__IO uint16_t *)(BANK1_LCD_D) = color;
  }
}

/*
=======================================
    x x方向的起始点
    y y方向的终止点
    w 要选定矩形的x方向长度
    h 要选定矩形的y方向长度
=======================================
*/
void nt35510_fill_x2(int x, int y, int w, int h, int color)
{
  nt35510_fill(2*x,2*y,2*w,2*h,color);
}

/*
=======================================
    填充缓存
=======================================
*/
#if 0 // NO DMA
void nt35510_bulk_x2(int x, int y, int w, int h)
{
  uint8_t xx[4] = { x >> 8, x, (x+w-1) >> 8, (x+w-1) };
  uint8_t yy[4] = { y >> 8, y, (y+h-1) >> 8, (y+h-1) };
  uint16_t *buf = lcd_buffer;
  int len = w * h;
  send_command(0x2A, 4, xx);
  send_command(0x2B, 4, yy);
  send_command(0x2C, 0, NULL);
  while (len-- > 0)
    ssp_senddata16(*buf++);
}
#else
void nt35510_bulk_x2(int x, int y, int w, int h)
{
  int i,j;
  uint16_t *buf = lcd_buffer;

  set_block(x*2, x*2+w*2-1, y*2, y*2+h*2-1);  // 扩展为2倍
  WriteComm(0x2c00);    // RAMWR

  if(config.light_theme){
    for(i=0;i<h;i++)for(int repeat=0;repeat<2;repeat++)for(j=0;j<w;j++){
      uint16_t pixel=light_pixel(buf[i*w+j]);
      *(__IO uint16_t *)BANK1_LCD_D=pixel;
      *(__IO uint16_t *)BANK1_LCD_D=pixel;
    }
    return;
  }
  for (i=0; i<h; i++)
  {
    for (j=0; j<w; j++)
    {
      *(__IO uint16_t *)(BANK1_LCD_D) = *buf;
      *(__IO uint16_t *)(BANK1_LCD_D) = *buf;
      buf++;
    }

    buf = buf-w;

    for (j=0; j<w; j++)
    {
      *(__IO uint16_t *)(BANK1_LCD_D) = *buf;
      *(__IO uint16_t *)(BANK1_LCD_D) = *buf;
      buf++;
    }
  }
}
#endif

void nt35510_drawchar_5x7_x2(uint8_t ch, int x, int y, uint16_t fg, uint16_t bg)
{
  uint16_t *buf = lcd_buffer;
  uint16_t bits;
  int c, r;
  for(c = 0; c < 7; c++) {
    bits = x5x7_bits[(ch * 7) + c] << 8;
    for (r = 0; r < 5; r++) {
      *buf++ = (0x8000 & bits) ? fg : bg;
      bits <<= 1;
    }
  }
  nt35510_bulk_x2(x, y, 5, 7);
}

void nt35510_drawstring_5x7_x2(const char *str, int x, int y, uint16_t fg, uint16_t bg)
{
  while (*str) {
    nt35510_drawchar_5x7_x2(*str, x, y, fg, bg);
    x += 5;
    str++;
  }
}

#define SWAP(x,y) do { int z=x; x = y; y = z; } while(0)

void nt35510_line_x2(int x0, int y0, int x1, int y1, uint16_t fg)
{
  if (x0 > x1) {
    SWAP(x0, x1);
    SWAP(y0, y1);
  }

  while (x0 <= x1) {
    int dx = x1 - x0 + 1;
    int dy = y1 - y0;
    if (dy >= 0) {
      dy++;
      if (dy > dx) {
        dy /= dx; dx = 1;
      } else {
        dx /= dy; dy = 1;
      }
    } else {
      dy--;
      if (-dy > dx) {
        dy /= dx; dx = 1;
      } else {
        dx /= -dy; dy = -1;
      }
    }
    if (dy > 0)
      nt35510_fill_x2(x0, y0, dx, dy, fg);
    else
      nt35510_fill_x2(x0, y0+dy, dx, -dy, fg);
    x0 += dx;
    y0 += dy;
  }
}

const font_t NF20x24 = { 20, 24, 1, 24, (const uint32_t *)numfont20x24 };
//const font_t NF32x24 = { 32, 24, 1, 24, (const uint32_t *)numfont32x24 };
//const font_t NF32x48 = { 32, 48, 2, 24, (const uint32_t *)numfont32x24 };

void nt35510_drawfont_x2(uint8_t ch, const font_t *font, int x, int y, uint16_t fg, uint16_t bg)
{
  uint16_t *buf = lcd_buffer;
  uint32_t bits;
  const uint32_t *bitmap = &font->bitmap[font->slide * ch];
  int c, r, j;

  for (c = 0; c < font->slide; c++) {
    for (j = 0; j < font->scaley; j++) {
      bits = bitmap[c];
      for (r = 0; r < font->width; r++) {
        *buf++ = (0x80000000UL & bits) ? fg : bg;
        bits <<= 1;
      }
    }
  }
  nt35510_bulk_x2(x, y, font->width, font->height);
}

#if 1
const uint16_t colormap[] = {
  BRG556(255,0,0), BRG556(0,255,0), BRG556(0,0,255),  // 蓝 红 绿
  BRG556(255,255,0), BRG556(0,255,255), BRG556(255,0,255)  // 紫 黄 青蓝
};

void nt35510_test(int mode)
{
  int x, y;
  int i;
  switch (mode) {
  default:
#if 1
    nt35510_fill_x2(0, 0, LCD_WIDTH, LCD_HEIGHT, 0);
    for (y = 0; y < LCD_HEIGHT; y++) {
      nt35510_fill_x2(0, y, LCD_WIDTH, 1, BRG556(y, (y + 120) % 256, LCD_HEIGHT-y));
    }
    break;
  case 1:
    nt35510_fill_x2(0, 0, LCD_WIDTH, LCD_HEIGHT, 0);
    for (y = 0; y < LCD_HEIGHT; y++) {
      for (x = 0; x < LCD_WIDTH; x++) {
        nt35510_pixel_x2(x, y, (y<<8)|x);
      }
    }
    break;
  case 2:
    //send_command16(0x55, 0xff00);
    nt35510_pixel_x2(64, 64, 0xaa55);
    break;
#endif
#if 1
    case 3:
      for (i = 0; i < 10; i++)
        nt35510_drawfont_x2(i, &NF20x24, i*20, 120, colormap[i%6], 0x0000);
      break;
#endif
#if 0
    case 4:
      draw_grid(10, 8, 29, 29, 15, 0, 0xffff, 0);
      break;
#endif
    case 4:
      nt35510_line_x2(0, 0, 399, 0, 0xffff);
      nt35510_line_x2(0, 0, 0, 239, 0xffff);
      nt35510_line_x2(0, 239, 399, 239, 0xffff);
      nt35510_line_x2(399, 0, 399, 239, 0xffff);
      break;
    }
}
#endif

/*
=======================================
    区块刷新
=======================================
*/
void nt35510_bulk(int x, int y, int w, int h)
{
  if (w <= 0 || h <= 0 || w > 4096 / h) return;
  if (x <= -w || y <= -h || x >= VIEW_WIDTH || y >= VIEW_HEIGHT) return;
  int left = x < 0 ? -x : 0;
  int top = y < 0 ? -y : 0;
  int right = x+w > VIEW_WIDTH ? VIEW_WIDTH-x : w;
  int bottom = y+h > VIEW_HEIGHT ? VIEW_HEIGHT-y : h;
  set_block(x+left, x+right-1, y+top, y+bottom-1);
  WriteComm(0x2c00);
  if(config.light_theme){
    for(int row=top;row<bottom;row++)for(int col=left;col<right;col++)
      *(__IO uint16_t *)BANK1_LCD_D=light_pixel(lcd_buffer[row*w+col]);
    return;
  }
  for (int row = top; row < bottom; row++)
    for (int col = left; col < right; col++)
      *(__IO uint16_t *)BANK1_LCD_D = lcd_buffer[row*w + col];
}

/*
=======================================
    显示字符
=======================================
*/
MWIMAGEBITS font_row(const MWCFONT *font,unsigned char ch,int row)
{
  if(ch>=127)ch='?';
  unsigned glyph=font->glyphs[ch];
  int pos=row-(int)(glyph&31);
  unsigned start=glyph>>5;
  if(pos<0)return 0;
  unsigned end=font->glyphs[ch+1]>>5;
  while(start<end){
    unsigned run=font->bits[font->scanlines[start++]];
    pos-=1+(int)(run&15);
    if(pos<0)return run&0xfff0;
  }
  return 0;
}

void nt35510_drawchar(const MWCFONT *font, uint8_t ch, int x, int y, uint16_t fg, uint16_t bg)
{
  uint16_t *buf = lcd_buffer;
  uint16_t bits;
  int c, r;
  for(c = 0; c < font->height; c++) {
    bits = font_row(font,ch,c);
    for (r = 0; r < font->maxwidth; r++) {
      *buf++ = (0x8000 & bits) ? fg : bg;
      bits <<= 1;
    }
  }
  nt35510_bulk(x, y, font->maxwidth, font->height);
}

/*
=======================================
    显示字符串
=======================================
*/
void nt35510_drawstring(const MWCFONT *font, const char *str, int x, int y, uint16_t fg, uint16_t bg)
{
  while (*str) {
    nt35510_drawchar(font, *str, x, y, fg, bg);
    x += font->maxwidth;
    str++;
  }
}

/*
=======================================
    显示字符
=======================================
*/
void nt35510_drawchar_x2(const MWCFONT *font, uint8_t ch, int x, int y, uint16_t fg, uint16_t bg)
{
  uint16_t *buf = lcd_buffer;
  uint16_t bits;
  int c, r;
  for(c = 0; c < font->height; c++) {
    bits = font_row(font,ch,c);
    for (r = 0; r < font->maxwidth; r++) {
      *buf++ = (0x8000 & bits) ? fg : bg;
      bits <<= 1;
    }
  }
  nt35510_bulk_x2(x, y, font->maxwidth, font->height);
}

/*
=======================================
    显示字符串
=======================================
*/
void nt35510_drawstring_x2(const MWCFONT *font, const char *str, int x, int y, uint16_t fg, uint16_t bg)
{
  while (*str) {
    nt35510_drawchar_x2(font, *str, x, y, fg, bg);
    x += font->maxwidth;
    str++;
  }
}

void nt35510_drawchar_5x7(uint8_t ch, int x, int y, uint16_t fg, uint16_t bg)
{
  uint16_t *buf = lcd_buffer;
  uint16_t bits;
  int c, r;
  for(c = 0; c < 14; c++) {  // 经过调整
    bits = font_row(&font_10x20,ch,c+2);  // 经过调整
    for (r = 0; r < 10; r++) {
      *buf++ = (0x8000 & bits) ? fg : bg;
      bits <<= 1;
    }
  }
  nt35510_bulk(x, y, 10, 14);
}

void nt35510_drawstring_5x7(const char *str, int x, int y, uint16_t fg, uint16_t bg)
{
  x = x*2;
  y = y*2;
  while (*str) {
    nt35510_drawchar_5x7(*str, x, y, fg, bg);
    x += 10;
    str++;
  }
}

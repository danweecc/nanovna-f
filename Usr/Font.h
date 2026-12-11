/*-----------------------------------------------------------------------------/
 * Module       : Font.h
 * Create       : 2019-07-11
 * Copyright    : hamelec.taobao.com
 * Author       : huanglong
 * Brief        : 
/-----------------------------------------------------------------------------*/
#ifndef _FONT_H
#define _FONT_H

typedef unsigned short	MWIMAGEBITS;	/* bitmap image unit size*/ 

/* Glyph offsets use 5 low bits for leading blanks. Each scanline index
 * selects a 12-bit row with a 4-bit repeat count minus one. */
typedef struct {
  unsigned char maxwidth, height;
  const MWIMAGEBITS *bits;
  const unsigned short *glyphs;
  const unsigned char *scanlines;
} MWCFONT;

MWIMAGEBITS font_row(const MWCFONT *font,unsigned char ch,int row);

#endif

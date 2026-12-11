#pragma once
#include "nanovna.h"

/* Physical panel coordinates after LCD rotation. Touch UI coordinates are half size. */
extern uint8_t panel_portrait;
void lcd_orientation(int portrait);
#define VIEW_WIDTH (panel_portrait ? PANEL_HEIGHT : PANEL_WIDTH)
#define VIEW_HEIGHT (panel_portrait ? PANEL_WIDTH : PANEL_HEIGHT)
enum {
  ANTENNA_TITLE_RIGHT=174, ANTENNA_PLOT_TOP=37, SWEEP_BUTTON_WIDTH=74, SWEEP_BUTTON_HEIGHT=36,
  REF_LEGEND_SPACING=56, REF_LEGEND_PAD=8, TAG_BUTTON_WIDTH=88, PANEL_MENU_WIDTH=120,
  KEY_WIDTH=64, KEY_HEIGHT=50, KEY_GAP=2, EDITOR_WIDTH=4*KEY_WIDTH+3*KEY_GAP+24, EDITOR_HEIGHT=324,
  PORTRAIT_MENU_TOP=544, SMITH_MARKER_TOP=596, SMITH_MARKER_ROW_HEIGHT=24
};
#define ANTENNA_PLOT_BOTTOM (panel_portrait?552:PANEL_HEIGHT-44)
#define BATTERY_X (panel_portrait?220:398)
#define SWEEP_BUTTON_X (VIEW_WIDTH-78)
#define REF_LEGEND_X (SWEEP_BUTTON_X-188)
#define TAG_BUTTON_X (VIEW_WIDTH-188)
#define FREQUENCY_LABEL_X (panel_portrait?8:TAG_BUTTON_X-128)
#define MARKER_READOUT_Y (panel_portrait?630:ANTENNA_PLOT_BOTTOM+19)
#define MARKER_READOUT_HIT_TOP (MARKER_READOUT_Y-7)
#define FOOTER_HIT_TOP (VIEW_HEIGHT-36)
#define TAG_HIT_LEFT (TAG_BUTTON_X-12)
#define MARKERS_HIT_LEFT (VIEW_WIDTH-96)
#define PLOT_RIGHT_OPEN (panel_portrait?VIEW_WIDTH:PANEL_WIDTH-PANEL_MENU_WIDTH)
#define EDITOR_LEFT (panel_portrait?(VIEW_WIDTH-EDITOR_WIDTH)/2:PANEL_WIDTH-EDITOR_WIDTH-12)
#define EDITOR_TOP (panel_portrait?450:(PANEL_HEIGHT-EDITOR_HEIGHT)/2)

/* Both the panel renderer and the chart tile renderer use physical pixels. */
static inline void draw_sweep_icon(int cx,int cy,int radius,int running,
                                   void (*fill)(int,int,int,int,int))
{
  int color = running ? 0xfca0 : 0x67d2; /* amber pause, green play */
  if (running) {
    int bar=radius/2;
    fill(cx-radius,cy-radius,bar,2*radius+1,color);
    fill(cx+radius-bar+1,cy-radius,bar,2*radius+1,color);
  } else {
    for (int y=-radius;y<=radius;y++) {
      int distance=y<0 ? -y : y;
      fill(cx-radius,cy+y,2*(radius-distance)+1,1,color);
    }
  }
}

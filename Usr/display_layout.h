#pragma once
#include "nanovna.h"

/* Native landscape pixels. Touch UI coordinates are half size. */
#define VIEW_WIDTH PANEL_WIDTH
#define VIEW_HEIGHT PANEL_HEIGHT
enum {
  ANTENNA_TITLE_RIGHT=174, ANTENNA_PLOT_TOP=37, SWEEP_BUTTON_WIDTH=74, SWEEP_BUTTON_HEIGHT=36,
  REF_LEGEND_SPACING=56, REF_LEGEND_PAD=8, TAG_BUTTON_WIDTH=88, PANEL_MENU_WIDTH=120,
  KEY_WIDTH=64, KEY_HEIGHT=50, KEY_GAP=2, EDITOR_WIDTH=4*KEY_WIDTH+3*KEY_GAP+24, EDITOR_HEIGHT=324
};
#define ANTENNA_PLOT_BOTTOM (PANEL_HEIGHT-44)
#define BATTERY_X (398)
#define SWEEP_BUTTON_X (VIEW_WIDTH-78)
#define REF_LEGEND_X (SWEEP_BUTTON_X-188)
#define TAG_BUTTON_X (VIEW_WIDTH-188)
#define FREQUENCY_LABEL_X (TAG_BUTTON_X-128)
#define MARKER_READOUT_Y (ANTENNA_PLOT_BOTTOM+19)
#define MARKER_READOUT_HIT_TOP (MARKER_READOUT_Y-7)
#define FOOTER_HIT_TOP (VIEW_HEIGHT-36)
#define TAG_HIT_LEFT (TAG_BUTTON_X-12)
#define MARKERS_HIT_LEFT (VIEW_WIDTH-96)
#define PLOT_RIGHT_OPEN (PANEL_WIDTH-PANEL_MENU_WIDTH)
#define EDITOR_LEFT (PANEL_WIDTH-EDITOR_WIDTH-12)
#define EDITOR_TOP ((PANEL_HEIGHT-EDITOR_HEIGHT)/2)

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

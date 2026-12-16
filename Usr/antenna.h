#ifndef ANTENNA_H
#define ANTENNA_H

#include "nanovna.h"

/* The legacy plot is only valid on the normal grid. The dense sweep
 * stages its next frame here, separate from the published live trace. */
typedef struct {
  char info[24], value[24];
  uint16_t color;
  uint8_t channel;
} legend_line_t;
typedef union {
  struct {
    uint32_t index[TRACES_MAX][SWEEP_POINTS];
    legend_line_t lines[TRACES_MAX];
  } plot;
  __fp16 dense[ANTENNA_POINTS][2];
} plot_workspace_t;
extern plot_workspace_t plot_workspace;
void panel_frame_poll(void);
int panel_input(int x,int y);

enum { AUTO_DIPS, AUTO_PEAKS, AUTO_BOTH };
extern uint8_t antenna_auto_kind, antenna_auto_count, antenna_sinc, antenna_thin;
void refresh_antenna_panel(void);
void delay_rotation(uint32_t hz, float ps, float *cosine, float *sine);
extern uint8_t antenna_scale;
extern unsigned antenna_low, antenna_high;
void bold_mhz(unsigned hz,int right,int y,uint16_t color);
extern uint32_t antenna_sweep_ms;
extern const uint16_t antenna_marker_colors[MARKER_COUNT];

enum { MODE_SWR, MODE_SMITH, MODE_VNA, MODE_CW=4 };
extern uint32_t full_redraw_ms, partial_redraw_ms;
extern uint8_t instrument_mode;
unsigned mode_point_limit(void);
unsigned mode_frequency_limit(void);
const char *mode_unit(void);
extern uint8_t zero_modes;
int mode_ref_matches(void);
int mode_ref_save(void);
void mode_ref_toggle(void);
int mode_ref_present(void);
void mode_output(void);
void generator_exit(uint32_t next_hz);
typedef struct {
  float osl[3][3][2];  /* 100 kHz, 1 MHz, 10 MHz */
  uint32_t valid;
} fixture_bank_t;
extern fixture_bank_t fixture_bank;
extern uint32_t lcr_hz;
void lcr_restore(uint32_t state);
int lcr_open(void);
extern int lcr_running;
void lcr_set_run(int run);
void lcr_poll(void);
void master_sample(uint32_t hz,float z[2]);
void lcr_sample(uint32_t hz,float z[2]);
int lcr_standard(int type,uint32_t hz,float z[2]);
void sweep_correct_s11(int i,float z[2]);
int lcr_correct(uint32_t hz,float z[2],const float fixture[3][2]);
void reflection_impedance(const float coeff[2],float *r,float *x);
int smith_nearest(int x,int y);
int antenna_active(void);
int trace_space(unsigned *available,unsigned *total);
const char *trace_save(void);
enum { TRACE_PAGE=5 };
extern char trace_names[TRACE_PAGE][13];
int trace_page(unsigned skip);
int trace_load(const char *name);
enum { TRACE_VIEW_TOP=48, TRACE_VIEW_BOTTOM=444 };
extern unsigned view_cursor;
extern uint8_t view_selected;
void trace_plot(const char *name);
void trace_pick(int x,int y);
typedef struct {
  uint32_t start, stop;
  uint16_t count, calibration;
  __fp16 sample[ANTENNA_POINTS][2];
} capture_t;
extern capture_t saved_view;
extern unsigned antenna_dense_count;
unsigned antenna_points(void);
uint32_t antenna_frequency(unsigned i);
marker_t *antenna_marker_bank(void);
void antenna_leave_dense(void);
void antenna_store_sample(int i, const float sample[2]);
void antenna_store_standard(int standard,const float raw[][2]);
int antenna_collect(int standard);
int antenna_finish_cal(void);
void antenna_read_sample(int i, float out[2]);
void antenna_coefficient(int term,int i,float out[2]);
void session_restore(void);
/* Negative restarts the idle timer, zero polls, positive saves immediately. */
void session_poll(int immediate);
int marker_set_used(int slot);
void refresh_marker_set_button(int slot);
void marker_set_usb(int argc,const char *argv[]);
void marker_set_action(int item);
int session_clear(void);
extern uint32_t session_generation;
extern uint8_t session_io_error, session_restoring;
unsigned antenna_encode_slot(void *buffer);
int antenna_decode_slot(const void *buffer);
#define OLD_ANTENNA_SLOT_MAGIC 0x414e5401u
#define ANTENNA_SLOT_MAGIC 0x414e5402u
void antenna_complete(uint32_t duration);
void antenna_grid_changed(void);
void antenna_invalidate(void);
uint8_t *antenna_sector_buffer(void);
void antenna_draw(void);
int antenna_marker_x(int id);
int antenna_marker_y(int id);
int antenna_pick_marker(int x,int y);
void antenna_remove_marker(int id);
void antenna_allow_auto_slots(void);
int antenna_marker_is_auto(int id);
int antenna_fix_marker(int id,uint32_t hz);
void antenna_manual(int id);
void antenna_unpin(int m);
unsigned antenna_pending_markers(void);
const char *antenna_marker_type(int id);
int antenna_find_marker(int direction, int kind);
void antenna_auto(void);
extern uint8_t antenna_tags_hidden;
extern uint8_t highlight_ham, marker_table;
enum { HAM_BAND_COUNT=12 };
typedef struct { uint32_t lo, hi; const char *name; } sweep_band_t;
extern const sweep_band_t sweep_bands[HAM_BAND_COUNT];
void antenna_toggle_tags(void);
int antenna_has_markers(void);
void antenna_marker_readout(int id, char *out, unsigned len);
enum { REF_CAPTURE, REF_TOGGLE, REF_COLOUR, REF_DELETE, REF_SAVE };
int antenna_reference(int slot, int action);
int antenna_ref_action_ready(int slot,int action);
int antenna_ref_visible(int slot);
typedef struct {
  uint32_t start,stop;
  uint16_t count,calibration,color;
  uint8_t session_only;
} antenna_ref_info_t;
antenna_ref_info_t antenna_ref_info(int slot);
void antenna_restore_refs(void);
int antenna_set_grid(uint32_t start, uint32_t stop, unsigned count);
uint32_t antenna_estimate(unsigned count);
#endif

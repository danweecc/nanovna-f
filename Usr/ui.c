/*
 * Copyright (c) 2014-2015, TAKAHASHI Tomohiro (TTRFTECH)
 * All rights reserved.
 *
 * This is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3, or (at your option)
 * any later version.
 *
 * The software is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with GNU Radio; see the file COPYING.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street,
 * Boston, MA 02110-1301, USA.
 */
#include "cmsis_os.h"
#include "board.h"
#include "system.h"
#include "touch_ctp.h"
#include "touch_rtp.h"
#include "nanovna.h"
#include "display_layout.h"
#include "antenna.h"
#include <stdlib.h>
#include <math.h>
#include <string.h>

extern char callsign[11];

uistat_t uistat = {
 // digit: 6,
 // current_trace: 0
 6, 0, 0, 0
};

#define NO_EVENT                    0
#define EVT_BUTTON_SINGLE_CLICK     0x01
#define EVT_BUTTON_DOUBLE_CLICK     0x02
#define EVT_BUTTON_DOWN_LONG        0x04
#define EVT_UP                      0x10
#define EVT_DOWN                    0x20

#define BUTTON_DOWN_LONG_TICKS      500  /* 1sec  */
#define BUTTON_DEBOUNCE_TICKS       20

/* lever switch assignment */
#define BIT_UP1                     K_DOWN_Pin
#define BIT_PUSH                    K_PUSH_Pin
#define BIT_DOWN1                   K_UP_Pin

#define READ_PORT                   ((uint16_t)GPIOC->IDR)
#define BUTTON_MASK                 0x0380  // PC9 PC8 PC7

/* Capture presses at the GPIO edge, even while the display is painting. */
typedef struct { uint16_t pin; uint32_t tick; } button_press_t;
static volatile button_press_t press_queue[16];
static volatile unsigned press_read, press_write;
static uint32_t release_tick[3];
static uint16_t seen_release;
static button_press_t current_press;
static uint16_t buttons_down;

enum { OP_NONE = 0, OP_LEVER, OP_TOUCH };
volatile uint8_t operation_requested = OP_NONE;

int8_t previous_marker = -1;
uint8_t marker_delta = TRUE;
uint8_t smith_value_format = SMITH_R_LC;
uint8_t marker_tracking;
uint8_t search_minimum;
enum { SEARCH_MAXIMUM, SEARCH_MINIMUM, SEARCH_LEFT, SEARCH_RIGHT, SEARCH_TRACKING };
static int8_t pending_marker_search = -1;

enum {
  UI_NORMAL, UI_MENU, UI_NUMERIC, UI_KEYPAD
};

enum {
  KM_START, KM_STOP, KM_CENTER, KM_SPAN, KM_CW, KM_SCALE, KM_REFPOS, KM_EDELAY,
  KM_ANT_START, KM_ANT_STOP, KM_ANT_CENTER, KM_ANT_SPAN, KM_ANT_POINTS, KM_ANT_STEP, KM_ANT_LOW, KM_ANT_HIGH, KM_ANT_MARKER, KM_LCR, KM_DATE, KM_TIME
};

uint8_t ui_mode = UI_NORMAL;
uint8_t keypad_mode;
int8_t selection = 0;

typedef struct {
  uint8_t type;
  const char *label;
  const void *reference;
} menuitem_t;

int8_t last_touch_status = FALSE;
int16_t last_touch_x;
int16_t last_touch_y;

#define EVT_TOUCH_NONE 0
#define EVT_TOUCH_DOWN 1
#define EVT_TOUCH_PRESSED 2
#define EVT_TOUCH_RELEASED 3

int awd_count;
//int touch_x, touch_y;

#define NUMINPUT_LEN 10

#define KP_CONTINUE 0
#define KP_DONE 1
#define KP_CANCEL 2

char kp_buf[11];
int8_t kp_index = 0;

void draw_frequencies(void);

void ui_mode_normal(void);
void ui_mode_menu(void);
void ui_mode_numeric(int _keypad_mode);
void ui_mode_keypad(int _keypad_mode);
void draw_menu(void);
void leave_ui_mode(void);
void erase_menu_buttons(void);
void ui_process_keypad(void);
void ui_process_numeric(void);
void touch_position(int *x, int *y);

static void draw_menu_button(const menuitem_t *menu,int i);
static void menu_push_submenu(const menuitem_t *submenu);
static void enter_menu(const menuitem_t *submenu);

static void button_edge(uint16_t pin)
{
  uint32_t now = HAL_GetTick();
#ifdef NANOVNA_HW32
  if(pin!=BIT_PUSH){
    static const int8_t delta[]={0,1,-1,0,-1,0,0,1,1,0,0,-1,0,-1,1,0};
    static uint8_t old=3;
    static int8_t steps;
    unsigned port=READ_PORT;
    unsigned phase=!!(port&K_UP_Pin)+2*!!(port&K_DOWN_Pin);
    if((phase^old)==3)steps=0;
    steps+=delta[old*4+phase];
    old=phase;
    if(steps<4 && steps>-4)return;
    /* Only menu navigation runs opposite to marker movement. */
    if(ui_mode==UI_MENU)steps=-steps;
    pin=steps>0?BIT_UP1:BIT_DOWN1;
    steps=0;
    goto enqueue;
  }
#endif
  unsigned key = pin == BIT_PUSH ? 0 : pin == BIT_UP1 ? 1 : 2;
  if (!(READ_PORT & pin)) {
    if (!(buttons_down & pin)) return;
    buttons_down &= ~pin;
    release_tick[key] = now;
    seen_release |= pin;
    return;
  }
  if (buttons_down & pin) return;
  buttons_down |= pin;
  if ((seen_release & pin) && now-release_tick[key] < BUTTON_DEBOUNCE_TICKS) return;
#ifdef NANOVNA_HW32
enqueue: ;
#endif
  unsigned next = (press_write+1) % 16;
  if (next == press_read) return;
  press_queue[press_write].pin = pin;
  press_queue[press_write].tick = now;
  press_write = next;
  operation_requested |= OP_LEVER;
}

static volatile unsigned panel_touch;
static int panel_x,panel_y;
int panel_input(int x,int y)
{
  if(x<0){
    if(x < -4 || y) return 0;
    uint32_t irq=__get_PRIMASK(); __disable_irq();
    unsigned next=(press_write+1)%16;
    if(next==press_read){__set_PRIMASK(irq);return 0;}
    press_queue[press_write].pin=x==-1?BIT_UP1:x==-2?BIT_DOWN1:BIT_PUSH;
    if(x==-4)press_queue[press_write].pin|=0x8000;
    press_queue[press_write].tick=HAL_GetTick();
    press_write=next;operation_requested|=OP_LEVER;
    __set_PRIMASK(irq);
    return 1;
  }
  if((unsigned)x>=VIEW_WIDTH || (unsigned)y>=VIEW_HEIGHT)return 0;
  uint32_t irq=__get_PRIMASK(); __disable_irq();
  if(panel_touch==1 || panel_touch==2){__set_PRIMASK(irq);return 0;}
  panel_x=x/2;panel_y=y/2;panel_touch=1;operation_requested|=OP_TOUCH;
  __set_PRIMASK(irq);
  return 1;
}
static int btn_check(void)
{
  uint32_t irq = __get_PRIMASK();
  __disable_irq();
  if (press_read == press_write) {
    __set_PRIMASK(irq);
    return 0;
  }
  current_press = press_queue[press_read];
  press_read = (press_read+1) % 16;
  if (press_read == press_write) operation_requested &= ~OP_LEVER;
  __set_PRIMASK(irq);
  return (current_press.pin & BIT_PUSH) ? EVT_BUTTON_SINGLE_CLICK :
         current_press.pin == BIT_UP1 ? EVT_UP : EVT_DOWN;
}

static int btn_wait_release(void)
{
  uint16_t pin = current_press.pin;
  current_press.pin = 0;
  if(pin & 0x8000)return EVT_BUTTON_DOWN_LONG;
  if (pin != BIT_PUSH) return 0;
  while ((READ_PORT & BIT_PUSH) && press_read == press_write) {
    if (HAL_GetTick()-current_press.tick >= BUTTON_DOWN_LONG_TICKS)
      return EVT_BUTTON_DOWN_LONG;
    chThdSleepMilliseconds(1);
  }
  return EVT_BUTTON_SINGLE_CLICK;
}

void bubble_sort(uint16_t arr[], int len)
{
  uint16_t temp;
  int i, j;
  for (i=0; i<len-1; i++) {     /* 外循环为排序趟数，len个数进行len-1趟 */
    for (j=0; j<len-1-i; j++) { /* 内循环为每趟比较的次数，第i趟比较len-i次 */
      if (arr[j] > arr[j+1]) {  /* 相邻元素比较，若逆序则交换（升序为左大于右，降序反之） */
        temp = arr[j];
        arr[j] = arr[j+1];
        arr[j+1] = temp;
      }
    }
  }
}

#define READ_TIMES 5  // 读取次数
int
touch_measure_y(void)
{
  // return GUI_TOUCH_X_MeasureX();
  uint8_t i = 0;
  uint16_t buf[READ_TIMES] = {0};
  uint16_t avg = 0;
  while(i < READ_TIMES) {
    buf[i] = TPReadY();
    i ++;
  }
  bubble_sort(buf, i);
  avg = (buf[1]+buf[2]+buf[3])/3;
  return avg;
}

int
touch_measure_x(void)
{
  // return GUI_TOUCH_X_MeasureY();
  uint8_t i = 0;
  uint16_t buf[READ_TIMES] = {0};
  uint16_t avg = 0;
  while(i < READ_TIMES) {
    buf[i] = TPReadX();
    i ++;
  }
  bubble_sort(buf, i);
  avg = (buf[1]+buf[2]+buf[3])/3;
  return avg;
}

void
touch_prepare_sense(void)
{

}

void
touch_start_watchdog(void)  // 开启 ADC 模拟看门狗
{
  touch_prepare_sense();
  /* 开启中断 */
  __HAL_GPIO_EXTI_CLEAR_IT(TP_IRQ_Pin);
  EXTI->IMR |= TP_IRQ_Pin;
}

int
touch_status(void)
{
  touch_prepare_sense();
  // return (!CTP_INT_IN());
  chThdSleepMilliseconds(20);
  if (touch_measure_x() < 4040) {
    return 1;
  } else {
    return 0;
  }
}

int touch_check(void)
{
  panel_frame_poll();
  if(panel_touch==1){panel_touch=2;return EVT_TOUCH_PRESSED;}
  if(panel_touch==2){panel_touch=3;return EVT_TOUCH_RELEASED;}
  panel_touch=0;
  // uint8_t buf[7];
  int stat = touch_status();    // 读取触摸状态
  if (stat) {                   // 触摸已按下
    /*
    chThdSleepMilliseconds(10);
    int x = touch_measure_x();  // 得到坐标值
    int y = touch_measure_y();  // 得到坐标值
    //if (touch_status()) {
      last_touch_x = x;
      last_touch_y = y;
    //}
    touch_prepare_sense();
    */
    /*
    osDelay(10);                // 10ms 读取一次
    ctp_readreg(0, (uint8_t *)&buf, 7);
    if ((buf[2]&0x0F) == 1) {
        last_touch_x = (uint16_t)(buf[5] & 0x0F)<<8 | (uint16_t)buf[6];
        last_touch_x /= 2;
        if (last_touch_x > LCD_WIDTH) {
            last_touch_x = LCD_WIDTH;
        }
        last_touch_y = 479 - ((uint16_t)(buf[3] & 0x0F)<<8 | (uint16_t)buf[4]);
        last_touch_y /= 2;
        if (last_touch_y > LCD_HEIGHT) {
            last_touch_y = LCD_HEIGHT;
        }
    } else {
        return EVT_TOUCH_NONE;  // 数据不对，退出
    }
    */
    int x = touch_measure_x();  // 读取 n 次，得到坐标值
    int y = touch_measure_y();  // 读取 n 次，得到坐标值
    //if (touch_status()) {
      last_touch_x = x;
      last_touch_y = y;
    //}
    touch_prepare_sense();
  }

  if (stat != last_touch_status) {
    last_touch_status = stat;
    if (stat) {  // 触摸按下
      return EVT_TOUCH_PRESSED;   // 之前为 0，现在为 1
    } else {     // 触摸释放
      return EVT_TOUCH_RELEASED;  // 之前为 1，现在为 0
    }
  } else {
    if (stat) 
      return EVT_TOUCH_DOWN;      // 长按
    else
      return EVT_TOUCH_NONE;      // 无效
  }
}

void touch_wait_release(void)
{
  int status;
  /* wait touch release */
  do {
    status = touch_check();
  } while(status != EVT_TOUCH_RELEASED);
}

extern void nt35510_line_x2(int, int, int, int, int);

void
touch_cal_exec(void)  // 触摸校准
{
  int status;
  int x1, x2, y1, y2;

  EXTI->IMR &= ~TP_IRQ_Pin;

  nt35510_fill_x2(0, 0, LCD_WIDTH, LCD_HEIGHT, 0);
  nt35510_line_x2(0, 31, 63, 31, 0xffff);
  nt35510_line_x2(31, 0, 31, 63, 0xffff);

  do {
    status = touch_check();
  } while(status != EVT_TOUCH_RELEASED);
  x1 = last_touch_x;
  y1 = last_touch_y;

  nt35510_fill_x2(0, 0, LCD_WIDTH, LCD_HEIGHT, 0);
  nt35510_line_x2(LCD_WIDTH-64, LCD_HEIGHT-32, LCD_WIDTH-1, LCD_HEIGHT-32, 0xffff);
  nt35510_line_x2(LCD_WIDTH-32, LCD_HEIGHT-64, LCD_WIDTH-32, LCD_HEIGHT-1, 0xffff);

  do {
    status = touch_check();
  } while(status != EVT_TOUCH_RELEASED);
  x2 = last_touch_x;
  y2 = last_touch_y;

  config.touch_cal[0] = x1;
  config.touch_cal[1] = y1;
  config.touch_cal[2] = (x2 - x1) * 16 / (LCD_WIDTH  - 64);
  config.touch_cal[3] = (y2 - y1) * 16 / (LCD_HEIGHT - 64);

  // dbprintf("x1 y1 x2 y2: %d %d, %d %d\r\n", x1, y1, x2, y2);

  redraw_frame();
  request_to_redraw_grid();
  //redraw_all();

  touch_start_watchdog();
}

void
touch_draw_test(void)
{
  int status;
  int x0, y0;
  int x1, y1;

  EXTI->IMR &= ~TP_IRQ_Pin;

  do {
    status = touch_check();
  } while(status != EVT_TOUCH_PRESSED);    // 无键则死等
  touch_position(&x0, &y0);                // 获取坐标

  // dbprintf("Event 0, X:%3d Y:%3d\r\n", x0, y0);

  do {
    status = touch_check();
    touch_position(&x1, &y1);              // 获取坐标
    
    nt35510_line_x2(x0, y0, x1, y1, 0xffff);  // 画线
    // dbprintf("Event 1, X:%3d Y:%3d\r\n", x1, y1);

    x0 = x1;
    y0 = y1;
    osDelay(50);
  } while(status != EVT_TOUCH_RELEASED);   // 按下则死等

  // dbprintf("Event 2, X:%3d Y:%3d\r\n", x0, y0);

  touch_start_watchdog();
}

void
touch_position(int *x, int *y)  // 真正的获取坐标
{
  if(panel_touch>=2){*x=panel_x;*y=panel_y;return;}
  int lx=31+(last_touch_x-config.touch_cal[0])*16/config.touch_cal[2];
  int ly=31+(last_touch_y-config.touch_cal[1])*16/config.touch_cal[3];
  lx=lx<0?0:lx>=LCD_WIDTH?LCD_WIDTH-1:lx;
  ly=ly<0?0:ly>=LCD_HEIGHT?LCD_HEIGHT-1:ly;
  *x=lx;
  *y=ly;
}

// type of menu item 
enum {
  MT_NONE,
  MT_BLANK,
  MT_SUBMENU,
  MT_CALLBACK,
  MT_CANCEL,
  MT_CLOSE
};

typedef void (*menuaction_cb_t)(int item);


static void menu_move_back(void);


static void menu_storage_error(const char *message);
static const menuitem_t menu_cal_step[],guard_items[];
static uint8_t guard_step,guard_fixture;
static void guard_prompt(int step,int fixture)
{
  guard_step=step;
  guard_fixture=fixture;
  selection=0;
  menu_push_submenu(guard_items);
}
static const uint8_t cal_order[]={CAL_OPEN,CAL_SHORT,CAL_LOAD,CAL_ISOLN,CAL_THRU};
static unsigned cal_step,cal_captured;
static uint8_t creating_master;

int master_cancel(void)
{
  return btn_check()&EVT_BUTTON_SINGLE_CLICK;
}
static uint32_t cal_last_tick,cal_minutes;
static int cal_age_known;
static const char *cal_feedback;

void cal_forget_age(void)
{
  cal_captured=0;
  cal_age_known=0;
  cal_feedback=NULL;
}

static unsigned cal_required(void)
{
  unsigned mask=CALSTAT_OPEN|CALSTAT_SHORT|CALSTAT_LOAD;
  if(instrument_mode==MODE_VNA)mask|=CALSTAT_ISOLN|CALSTAT_THRU;
  return mask;
}

static void menu_calop_cb(int item)
{
  if(item!=6 && !(cal_required() & (1u<<cal_order[item])))return;
  creating_master=item==6;
  cal_step=creating_master?0:item;
  cal_feedback=NULL;
  menu_push_submenu(menu_cal_step);
}

static const char *cal_error_message(int result)
{
  switch(result){
  case CAL_CHECK_LOAD:  return "Looks like a 50 " S_OHM " load. Check PORT 1.";
  case CAL_CHECK_OPEN:  return "Looks open. Check PORT 1.";
  case CAL_CHECK_SHORT: return "Looks shorted. Check PORT 1.";
  case CAL_CHECK_CONFLICT: return "Standards conflict. Check and retry.";
  case CAL_CHECK_UNKNOWN: return "Unclear reading. Check and retry.";
  default: return "Reading failed. Check connection and retry.";
  }
}

static void menu_capture_standard(int item)
{
  (void)item;
  unsigned bit=1u<<cal_order[cal_step];
  cal_feedback="Measuring...";
  draw_menu();
  extern int master_capture(int type,unsigned step);
  int result=creating_master?master_capture(cal_order[cal_step],cal_step):cal_capture_guided(cal_order[cal_step],cal_age_known || !cal_captured);
  if(result==CAL_CHECK_WARN){cal_feedback=NULL;guard_prompt(cal_step,0);return;}
  if(result!=CAL_CAPTURE_OK){
    cal_feedback=result<0?"Stopped. Retry or go back.":
      creating_master && !result?"Check storage and readings. Retry.":cal_error_message(result);
    draw_menu();
    return;
  }
  if(creating_master){
    cal_feedback=NULL;
    if(++cal_step<3){draw_menu();return;}
    creating_master=0;
    cal_feedback="Master saved and applied.";
    cal_auto_interpolate=AUTO_CAL_MASTER;
    antenna_grid_changed();
    cal_last_tick=HAL_GetTick();
    cal_age_known=1;
    cal_minutes=0;
    menu_move_back();
    return;
  }
  if(cal_age_known)cal_captured=0;
  cal_age_known=0;
  cal_captured|=bit;
  cal_feedback=NULL;
  unsigned required=cal_required();
  if((cal_captured & required)!=required){
    /* Advance to a missing standard even if the operator started mid-list. */
    for(unsigned i=0;i<sizeof cal_order;i++){
      if((required & ~cal_captured) & (1u<<cal_order[i])){
        cal_step=i;
        break;
      }
    }
    draw_menu();
    return;
  }
  /* cal_done() clears the guide bookkeeping when solving the small grid. */
  unsigned captured=cal_captured;
  if(antenna_dense_count){
    if(!antenna_finish_cal()){
      cal_feedback="Check Open, Short and Load, then retry.";
      draw_menu();return;
    }
  }else cal_done();
  cal_status=(cal_status & ~CAL_STANDARD_MASK) | (captured<<CAL_STANDARD_SHIFT);
  cal_captured=captured;
  cal_age_known=1;
  cal_last_tick=HAL_GetTick();
  cal_minutes=0;
  cal_feedback=NULL;
  menu_move_back();
}

static void select_cal_source(int item)
{
  cal_feedback=NULL;
  if(item==AUTO_CAL_MASTER){
    if(!master_load()){
      cal_feedback="Check FILE/MASTER.CAL";
      menu_move_back();
      return;
    }
  }else if(item==AUTO_CAL_SLOTS){
    if(!cal_select(-1)){
      cal_forget_age();
      cal_source=cal_status=0;
      cal_feedback="No matching slot";
    }
  }
  cal_auto_interpolate=item;
  if(item)antenna_grid_changed();
  menu_move_back();
}

static void
menu_cal2_cb(int item)
{
  switch (item) {
  case 1: // RESET
    cal_source=0;
    cal_forget_age();
    cal_status = 0;
    break;
  case 2: // CORRECTION
    // toggle applying correction
    if (antenna_dense_count ? (cal_status & CALSTAT_ER) : cal_status)
      cal_status ^= CALSTAT_APPLY;
    break;
  }
  draw_menu();
}

static void
menu_storage_error(const char *message)
{
  nt35510_drawstring_5x7_x2(message, 40, 40, 0xffff, 0x0000);
  osDelay(1200);
  request_to_redraw_grid();
}

static void
menu_recall_cb(int item)
{
  if (item < 0 || item >= SAVEAREA_MAX)
    return;
  if (caldata_recall(item) == 0) {
    config.default_loadcal = item;
    int result = config_save();
    menu_move_back();
    ui_mode_normal();
    update_frequencies();
    draw_cal_status();
    if (result != 0)
      menu_storage_error("BOOT SLOT SAVE FAILED");
  } else {
    menu_storage_error("NO VALID CALIBRATION");
  }
}

static void
menu_save_cb(int item)
{
  if (item < 0 || item >= SAVEAREA_MAX)
    return;
  if (caldata_save(item) == 0) {
    config.default_loadcal = item;
    int result = config_save();
    menu_move_back();
    ui_mode_normal();
    draw_cal_status();
    if (result != 0)
      menu_storage_error("BOOT SLOT SAVE FAILED");
  } else {
    menu_storage_error("CALIBRATION SAVE FAILED");
  }
}

static void
menu_measurement_cb(int item)
{
  uint32_t lo=antenna_frequency(0),hi=antenna_frequency(antenna_points()-1);
  unsigned n=antenna_points();
  if(item<0 || item==3 || item>MODE_CW)return;
  /* A generator requires an explicit start, even on re-selection.
   * Its stopped state must not pause the next analyser. */
  generator_exit(item>=MODE_CW?0:lo);
  if(item>=MODE_CW)sweep_enabled=FALSE;
  else if(instrument_mode>=MODE_CW)sweep_enabled=TRUE;
  int old_mode=instrument_mode;
  instrument_mode=item;
  unsigned limit=mode_frequency_limit();
  if(lo>limit)lo=START_MIN;
  if(hi>limit)hi=limit;
  if(n>mode_point_limit())n=mode_point_limit();

  if(n!=antenna_points() || lo!=antenna_frequency(0) || hi!=antenna_frequency(antenna_points()-1))
    antenna_set_grid(lo,hi,n);
  else if(item<MODE_CW && old_mode!=item &&
          (old_mode>=MODE_CW || ((item==MODE_VNA)!=(old_mode==MODE_VNA)))){
    /* A freshly measured, unsaved two-port solution also works for S11. */
    int need_thru=item==MODE_VNA && !(cal_status&CALSTAT_ET);
    if(need_thru || cal_auto_interpolate==AUTO_CAL_MASTER || (cal_auto_interpolate && (cal_source || !cal_status)))cal_grid_changed();
  }
  int t=item==MODE_SMITH?2:item==MODE_VNA?1:0;
  trace[t].channel=item==MODE_VNA;
  set_trace_type(t,item==MODE_SMITH?TRC_SMITH:item==MODE_SWR?TRC_SWR:TRC_LOGMAG);
  antenna_grid_changed();
  mode_output();
  request_to_redraw_grid();
  ui_mode_normal();
}

static void
menu_format_cb(int item)
{
  switch (item) {
  case 0:
    set_trace_type(uistat.current_trace, TRC_LOGMAG);
    break;
  case 1:
    set_trace_type(uistat.current_trace, TRC_PHASE);
    break;
  case 2:
    set_trace_type(uistat.current_trace, TRC_DELAY);
    break;

  }

  request_to_redraw_grid();
  ui_mode_normal();
  //redraw_all();
}

static void
menu_format2_cb(int item)
{
  static const uint8_t types[] = {TRC_POLAR, TRC_LINEAR, TRC_REAL, TRC_IMAG, TRC_R, TRC_X};
  set_trace_type(uistat.current_trace, types[item]);
  request_to_redraw_grid();
  ui_mode_normal();
}

static void
menu_format3_cb(int item)
{
  set_trace_type(uistat.current_trace, item == 0 ? TRC_Z : TRC_Q);
  request_to_redraw_grid();
  ui_mode_normal();
}

static void
menu_channel_cb(int item)
{
  if (item < 0 || item >= 2)
    return;
  set_trace_channel(uistat.current_trace, item);
  draw_menu();
}

static void
menu_touchcal_cb(int item)
{
  touch_cal_exec();
  menu_move_back();
  ui_mode_normal();
  if (config_save() != 0)
    menu_storage_error("TOUCH CONFIG SAVE FAILED");
}

static void
menu_native_plot_cb(int item)
{
  config.plot_resolution = NATIVE_PLOT ? 0 : NATIVE_PLOT_MODE;
  plot_into_index(measured);
  request_to_redraw_grid();
  draw_menu();
}

static void
menu_touchtest_cb(int item)
{
  int last_x = 0, last_y = 0;
  int drawing = FALSE;

  EXTI->IMR &= ~TP_IRQ_Pin;
  nt35510_fill(0,0,VIEW_WIDTH,VIEW_HEIGHT,0);
  int targets[5][2];
  char output[56];
  for(int i=0;i<5;i++){
    int x=i==4?VIEW_WIDTH/2:(i&1)?VIEW_WIDTH-24:24;
    int y=i==4?VIEW_HEIGHT/2:(i&2)?VIEW_HEIGHT-24:24;
    targets[i][0]=x;targets[i][1]=y;
    nt35510_fill(x-10,y,21,1,0x5dff);
    nt35510_fill(x,y-10,1,21,0x5dff);
  }
  menu_text_at("Tap targets. Press center button to exit.",12,58,0xffff,0,22);
  if(instrument_mode==MODE_SMITH){
    snprintf(output,sizeof output,"Chart redraw: full %u ms, partial %u ms",full_redraw_ms,partial_redraw_ms);
    menu_text_at(output,12,85,0xffff,0,22);
  }
  while (!(btn_check() & EVT_BUTTON_SINGLE_CLICK)) {
    int status = touch_check();
    if (status == EVT_TOUCH_DOWN || status == EVT_TOUCH_PRESSED) {
      int x, y;
      touch_position(&x,&y);
      x*=2;y*=2;
      if(drawing)nt35510_line(last_x,last_y,x,y,0xffff);
      else{
        int best=0,distance=INT32_MAX;
        for(int i=0;i<5;i++){
          int dx=x-targets[i][0],dy=y-targets[i][1],d=dx*dx+dy*dy;
          if(d<distance){best=i;distance=d;}
        }
        snprintf(output,sizeof output,"X %d  Y %d    dx %+d  dy %+d px",x,y,x-targets[best][0],y-targets[best][1]);
        nt35510_fill(8,112,VIEW_WIDTH-16,30,0);
        menu_text_at(output,12,112,0xfe8a,0,22);
        nt35510_fill(x-2,y-2,5,5,0xfe8a);
      }
      last_x = x;
      last_y = y;
      drawing = TRUE;
    } else {
      drawing = FALSE;
    }
    osDelay(20);
  }
  touch_start_watchdog();
  redraw_frame();
  request_to_redraw_grid();
  draw_menu();
}

static const uint8_t brightness_levels[] = { 10, 25, 50, 75, 100 };

static void
menu_brightness_cb(int item)
{
  set_brightness(brightness_levels[item]);
  draw_menu();
}

/*
static void 
choose_active_marker(void)
{
  int i;
  for (i = 0; i < 4; i++)
    if (markers[i].enabled) {
      active_marker = i;
      return;
    }
  active_marker = -1;
} */

static void
menu_scale_cb(int item)
{
  int status;
  status = btn_wait_release();
  if (status & EVT_BUTTON_DOWN_LONG) {
    ui_mode_keypad(KM_SCALE + item);
    ui_process_keypad();
  } else {
    ui_mode_numeric(KM_SCALE + item);
    ui_process_numeric();
  }
}

static void
menu_stimulus_cb(int item)
{
  int status;
  switch (item) {
  case 0: /* START */
  case 1: /* STOP */
  case 2: /* CENTER */
  case 3: /* SPAN */
  case 4: /* CW */
    status = btn_wait_release();
    if (status & EVT_BUTTON_DOWN_LONG) {
      ui_mode_keypad(item);
      ui_process_keypad();
    } else {
      ui_mode_numeric(item);
      ui_process_numeric();
    }
    break;
  case 5: /* PAUSE */
    toggle_sweep();
    // menu_move_back();
    // ui_mode_normal();
    draw_menu();
    break;
  }
}


static void
menu_amateur_band_cb(int item)
{
  set_sweep_frequency(ST_START, sweep_bands[item].lo);
  set_sweep_frequency(ST_STOP, sweep_bands[item].hi);
  ui_mode_normal();
  draw_cal_status();
}

static uint32_t
get_marker_frequency(int marker)
{
  if (marker < 0 || marker >= MARKER_COUNT)
    return 0;
  if (!antenna_marker_bank()[marker].enabled)
    return 0;
  return antenna_marker_bank()[marker].frequency;
}

static void
menu_marker_op_cb(int item)
{
  uint32_t freq = get_marker_frequency(active_marker);
  if (!freq)
    return; // no active marker

  switch (item) {
  case 0: /* MARKER->START */
    set_sweep_frequency(ST_START, freq);
    break;
  case 1: /* MARKER->STOP */
    set_sweep_frequency(ST_STOP, freq);
    break;
  case 2: /* MARKER->CENTER */
    set_sweep_frequency(ST_CENTER, freq);
    break;
  case 3: /* MARKERS->SPAN */
    {
      if (previous_marker == active_marker)
        return;
      uint32_t freq2 = get_marker_frequency(previous_marker);
      if (!freq2)
        return;
      if (freq > freq2) {
        freq2 = freq;
        freq = get_marker_frequency(previous_marker);
      }
      set_sweep_frequency(ST_START, freq);
      set_sweep_frequency(ST_STOP, freq2);
#if 0
      int32_t span = (freq - freq2) * 2;
      if (span < 0) span = -span;
      set_sweep_frequency(ST_SPAN, span);
#endif
    }
    break;
  }
  ui_mode_normal();
  draw_cal_status();
  //redraw_all();
}

static void
apply_marker_search(int action)
{
  if (active_marker < 0 || !markers[active_marker].enabled)
    return;
  int t = uistat.current_trace;
  if (!trace[t].enabled) {
    for (t = 0; t < TRACES_MAX && !trace[t].enabled; t++)
      ;
    if (t == TRACES_MAX)
      return;
  }

  const int old_index = markers[active_marker].index;
  const int direction = action == SEARCH_LEFT ? -1 : action == SEARCH_RIGHT ? 1 : 0;
  const int next = trace_find_extremum(t, old_index, direction, search_minimum);
  if (next >= 0 && next != old_index) {
    markers[active_marker].index = next;
    markers[active_marker].frequency = frequencies[next];
    request_to_redraw_grid();
  }
}

void marker_update_after_sweep(void)
{
  if (antenna_active()) {
    pending_marker_search = -1;
    return;
  }
  if (pending_marker_search >= 0) {
    apply_marker_search(pending_marker_search);
    pending_marker_search = -1;
  } else if (marker_tracking) {
    apply_marker_search(search_minimum ? SEARCH_MINIMUM : SEARCH_MAXIMUM);
  }
}

static void
menu_marker_search_cb(int item)
{
  if (item == SEARCH_TRACKING) {
    marker_tracking = !marker_tracking;
    draw_menu();
    return;
  }
  if (item == SEARCH_MAXIMUM || item == SEARCH_MINIMUM)
    search_minimum = item == SEARCH_MINIMUM;
  if (sweep_enabled)
    pending_marker_search = item;
  else
    apply_marker_search(item);
  ui_mode_normal();
}

static void
menu_marker_delta_cb(int item)
{
  marker_delta = !marker_delta;
  request_to_redraw_grid();
  draw_menu();
}

static void
menu_smith_value_cb(int item)
{
  smith_value_format = item;
  request_to_redraw_grid();
  ui_mode_normal();
}

static void
menu_marker_sel_cb(int item)
{
  if (item >= 0 && item < 4) {
    if (active_marker == item) {
      markers[active_marker].enabled = FALSE;
      active_marker = previous_marker;
      if (active_marker < 0 || !markers[active_marker].enabled) {
        active_marker = -1;
        for (int m = 0; m < 4; m++)
          if (markers[m].enabled) {
            active_marker = m;
            break;
          }
      }
      previous_marker = -1;
    } else {
      previous_marker = active_marker;
      active_marker = item;
      markers[active_marker].enabled = TRUE;
    }
  } else if (item == 4) {
    // ALL OFF
    for(int m=0;m<MARKER_COUNT;m++){markers[m].enabled=FALSE;antenna_manual(m);}
    antenna_auto_count=0;
    previous_marker = -1;
    active_marker = -1;
    pending_marker_search = -1;
  }

  request_to_redraw_grid();
  ui_mode_normal();
}

static const menuitem_t menu_cal_step[] = {
  { MT_CALLBACK, "CAL", menu_capture_standard },
  { MT_CANCEL, S_LARROW" BACK", NULL },
  { MT_NONE, NULL, NULL }
};

const menuitem_t menu_calop[] = {
  { MT_CALLBACK, "OPEN", menu_calop_cb },
  { MT_CALLBACK, "SHORT", menu_calop_cb },
  { MT_CALLBACK, "LOAD", menu_calop_cb },
  { MT_CALLBACK, "ISOLATION", menu_calop_cb },
  { MT_CALLBACK, "THRU", menu_calop_cb },
  { MT_CANCEL, S_LARROW" BACK", NULL },
  { MT_NONE, NULL, NULL } // sentinel
};

const menuitem_t menu_save[] = {
  { MT_CALLBACK, "SAVE 0", menu_save_cb },
  { MT_CALLBACK, "SAVE 1", menu_save_cb },
  { MT_CALLBACK, "SAVE 2", menu_save_cb },
  { MT_CALLBACK, "SAVE 3", menu_save_cb },
  { MT_CALLBACK, "SAVE 4", menu_save_cb },
  { MT_CALLBACK, "SAVE 5", menu_save_cb },
  { MT_CALLBACK, "SAVE 6", menu_save_cb },
  { MT_CANCEL, S_LARROW" BACK", NULL },
  { MT_NONE, NULL, NULL } // sentinel
};

extern const menuitem_t menu_recall[];
static const menuitem_t cal_sources[] = {
  { MT_CALLBACK, "OFF", select_cal_source },
  { MT_CALLBACK, "SLOTS", select_cal_source },
  { MT_CALLBACK, "MASTER", select_cal_source },
  { MT_CANCEL, S_LARROW" BACK", NULL },
  { MT_NONE, NULL, NULL }
};
const menuitem_t menu_cal[] = {
  { MT_SUBMENU, "CALIBRATE", menu_calop },
  { MT_CALLBACK, "RESET", menu_cal2_cb },
  { MT_CALLBACK, "CORRECTION", menu_cal2_cb },
  { MT_SUBMENU, "LOAD SLOT", menu_recall },
  { MT_SUBMENU, "SAVE SLOT", menu_save },
  { MT_SUBMENU, "AUTO CAL", cal_sources },
#ifndef NANOVNA_CAL_STORAGE_READONLY
  { MT_CALLBACK, "\2CREATE\0MASTER", menu_calop_cb },
#endif
  { MT_CANCEL, S_LARROW" BACK", NULL },
  { MT_NONE, NULL, NULL } // sentinel
};

static const menuitem_t menu_format3[] = {
  { MT_CALLBACK, "|Z|", menu_format3_cb },
  { MT_CALLBACK, "Q FACTOR", menu_format3_cb },
  { MT_CANCEL, S_LARROW" BACK", NULL },
  { MT_NONE, NULL, NULL }
};

const menuitem_t menu_format2[] = {
  { MT_CALLBACK, "POLAR", menu_format2_cb },
  { MT_CALLBACK, "LINEAR", menu_format2_cb },
  { MT_CALLBACK, "REAL", menu_format2_cb },
  { MT_CALLBACK, "IMAG", menu_format2_cb },
  { MT_CALLBACK, "RESISTANCE", menu_format2_cb },
  { MT_CALLBACK, "REACTANCE", menu_format2_cb },
  { MT_SUBMENU, S_RARROW" MORE", menu_format3 },
  { MT_CANCEL, S_LARROW" BACK", NULL },
  { MT_NONE, NULL, NULL } // sentinel
};

const menuitem_t menu_format[] = {
  { MT_CALLBACK, "LOGMAG", menu_format_cb },
  { MT_CALLBACK, "PHASE", menu_format_cb },
  { MT_CALLBACK, "DELAY", menu_format_cb },
  { MT_SUBMENU, S_RARROW" MORE", menu_format2 },
  { MT_CANCEL, S_LARROW" BACK", NULL },
  { MT_NONE, NULL, NULL } // sentinel
};

const menuitem_t menu_scale[] = {
  { MT_CALLBACK, "SCALE/DIV", menu_scale_cb },
  { MT_CALLBACK, "\2REFERENCE\0POSITION", menu_scale_cb },
  { MT_CALLBACK, "\2ELECTRICAL\0DELAY", menu_scale_cb },
  { MT_CANCEL, S_LARROW" BACK", NULL },
  { MT_NONE, NULL, NULL } // sentinel
};


const menuitem_t menu_channel[] = {
  { MT_CALLBACK, "\2S11\0REFLECT", menu_channel_cb },
  { MT_CALLBACK, "\2S21\0THROUGH", menu_channel_cb },
  { MT_CANCEL, S_LARROW" BACK", NULL },
  { MT_NONE, NULL, NULL } // sentinel
};

static const menuitem_t menu_utilities[];
const menuitem_t menu_display[] = {
  { MT_CALLBACK, "\2SWR\0Analyzer", menu_measurement_cb },
  { MT_CALLBACK, "SMITH S11", menu_measurement_cb },
  { MT_CALLBACK, "\2TRANSMISSION\0S21", menu_measurement_cb },
  { MT_SUBMENU, "UTILITIES", menu_utilities },
  { MT_CANCEL, S_LARROW" BACK", NULL },
  { MT_NONE, NULL, NULL } // sentinel
};

static const menuitem_t menu_amateur_bands[];
const menuitem_t menu_stimulus[] = {
  { MT_CALLBACK, "START", menu_stimulus_cb },
  { MT_CALLBACK, "STOP", menu_stimulus_cb },
  { MT_CALLBACK, "CENTER", menu_stimulus_cb },
  { MT_CALLBACK, "SPAN", menu_stimulus_cb },
  { MT_SUBMENU, "BANDS", menu_amateur_bands },
  { MT_CALLBACK, "\2PAUSE\0SWEEP", menu_stimulus_cb },
  { MT_CANCEL, S_LARROW" BACK", NULL },
  { MT_NONE, NULL, NULL } // sentinel
};

const menuitem_t menu_marker_sel[] = {
  { MT_CALLBACK, "MARKER 1", menu_marker_sel_cb },
  { MT_CALLBACK, "MARKER 2", menu_marker_sel_cb },
  { MT_CALLBACK, "MARKER 3", menu_marker_sel_cb },
  { MT_CALLBACK, "MARKER 4", menu_marker_sel_cb },
  { MT_CALLBACK, "ALL OFF", menu_marker_sel_cb },
  { MT_CANCEL, S_LARROW" BACK", NULL },
  { MT_NONE, NULL, NULL } // sentinel
};

static const menuitem_t menu_marker_search[] = {
  { MT_CALLBACK, "MAXIMUM", menu_marker_search_cb },
  { MT_CALLBACK, "MINIMUM", menu_marker_search_cb },
  { MT_CALLBACK, S_LARROW" LEFT", menu_marker_search_cb },
  { MT_CALLBACK, S_RARROW" RIGHT", menu_marker_search_cb },
  { MT_CALLBACK, "TRACKING", menu_marker_search_cb },
  { MT_CANCEL, S_LARROW" BACK", NULL },
  { MT_NONE, NULL, NULL }
};

static const menuitem_t menu_marker_operations[] = {
  { MT_CALLBACK, S_RARROW"START", menu_marker_op_cb },
  { MT_CALLBACK, S_RARROW"STOP", menu_marker_op_cb },
  { MT_CALLBACK, S_RARROW"CENTER", menu_marker_op_cb },
  { MT_CALLBACK, S_RARROW"SPAN", menu_marker_op_cb },
  { MT_CANCEL, S_LARROW" BACK", NULL },
  { MT_NONE, NULL, NULL }
};

static const menuitem_t menu_smith_value[] = {
  { MT_CALLBACK, "LIN", menu_smith_value_cb },
  { MT_CALLBACK, "LOG", menu_smith_value_cb },
  { MT_CALLBACK, "Re+Im", menu_smith_value_cb },
  { MT_CALLBACK, "R+Xj", menu_smith_value_cb },
  { MT_CALLBACK, "R+L/C", menu_smith_value_cb },
  { MT_CANCEL, S_LARROW" BACK", NULL },
  { MT_NONE, NULL, NULL }
};

const menuitem_t menu_marker[] = {
  { MT_SUBMENU, "\2SELECT\0MARKER", menu_marker_sel },
  { MT_SUBMENU, "SEARCH", menu_marker_search },
  { MT_SUBMENU, "OPERATIONS", menu_marker_operations },
  { MT_SUBMENU, "\2SMITH\0VALUE", menu_smith_value },
  { MT_CALLBACK, "DELTA", menu_marker_delta_cb },
  { MT_CANCEL, S_LARROW" BACK", NULL },
  { MT_NONE, NULL, NULL }
};

const menuitem_t menu_recall[] = {
  { MT_CALLBACK, "RECALL 0", menu_recall_cb },
  { MT_CALLBACK, "RECALL 1", menu_recall_cb },
  { MT_CALLBACK, "RECALL 2", menu_recall_cb },
  { MT_CALLBACK, "RECALL 3", menu_recall_cb },
  { MT_CALLBACK, "RECALL 4", menu_recall_cb },
  { MT_CALLBACK, "RECALL 5", menu_recall_cb },
  { MT_CALLBACK, "RECALL 6", menu_recall_cb },
  { MT_CANCEL, S_LARROW" BACK", NULL },
  { MT_NONE, NULL, NULL } // sentinel
};

static const menuitem_t menu_amateur_bands[] = {
  { MT_CALLBACK, "80 m", menu_amateur_band_cb },
  { MT_CALLBACK, "40 m", menu_amateur_band_cb },
  { MT_CALLBACK, "20 m", menu_amateur_band_cb },
  { MT_CALLBACK, "10 m", menu_amateur_band_cb },
  { MT_CALLBACK, "2 m", menu_amateur_band_cb },
  { MT_CALLBACK, "70 cm", menu_amateur_band_cb },
  { MT_CANCEL, S_LARROW" BACK", NULL },
  { MT_NONE, NULL, NULL }
};

static const menuitem_t menu_brightness[] = {
  { MT_CALLBACK, "10%", menu_brightness_cb },
  { MT_CALLBACK, "25%", menu_brightness_cb },
  { MT_CALLBACK, "50%", menu_brightness_cb },
  { MT_CALLBACK, "75%", menu_brightness_cb },
  { MT_CALLBACK, "100%", menu_brightness_cb },
  { MT_CANCEL, S_LARROW" BACK", NULL },
  { MT_NONE, NULL, NULL }
};

static void select_theme(int item)
{
  config.light_theme=item;
  redraw_frame();
  request_to_redraw_grid();
  draw_menu();
}
static const menuitem_t theme_items[]={
  {MT_CALLBACK,"DARK",select_theme},{MT_CALLBACK,"LIGHT",select_theme},
  {MT_CALLBACK,"SLATE",select_theme},{MT_CALLBACK,"AMBER",select_theme},
  {MT_CANCEL,S_LARROW" BACK",NULL},{MT_NONE,NULL,NULL}};
static const menuitem_t version_items[]={
  { MT_CANCEL,S_LARROW" BACK",NULL },{ MT_NONE,NULL,NULL }};
static const menuitem_t menu_config[] = {
  { MT_CALLBACK, "TOUCH CAL", menu_touchcal_cb },
  { MT_CALLBACK, "TOUCH TEST", menu_touchtest_cb },
  { MT_SUBMENU, "\2LCD\0BRIGHTNESS", menu_brightness },
  { MT_CANCEL, S_LARROW" BACK", NULL },
  { MT_NONE, NULL, NULL }
};

static void menu_cw_cb(int item)
{
  (void)item;
  menu_stimulus_cb(KM_CW);
}

static void menu_utility_cb(int item)
{
  (void)item;
  menu_measurement_cb(MODE_CW);
}
static const menuitem_t lcr_items[];
static void open_lcr(int item)
{
  (void)item;
  generator_exit(lcr_hz);
  lcr_running=1;
  menu_push_submenu(lcr_items);
}
static const menuitem_t menu_utilities[] = {
  { MT_CALLBACK, "\2SIGNAL\0GENERATOR", menu_utility_cb },
  { MT_CALLBACK, "LCR METER", open_lcr },
  { MT_CANCEL, S_LARROW" BACK", NULL },
  { MT_NONE, NULL, NULL }
};

#ifdef NANOVNA_HW32
static clock32_t clock_edit;
static void clock_action(int item);
static const menuitem_t clock_items[]={
#ifndef NANOVNA_CAL_STORAGE_READONLY
  {MT_CALLBACK,"DATE",clock_action},{MT_CALLBACK,"TIME",clock_action},
  {MT_CALLBACK,"SET CLOCK",clock_action},
#endif
  {MT_CANCEL,S_LARROW" BACK",NULL},{MT_NONE,NULL,NULL}};
#endif
static const menuitem_t menu_system[] = {
  { MT_SUBMENU, "\2PORT\0CONFIG", menu_channel },
#ifdef NANOVNA_HW32
  {MT_CALLBACK,"DATE/TIME",clock_action},
#endif
  { MT_SUBMENU, "CAL", menu_cal },
  { MT_SUBMENU, "CONFIG", menu_config },
  { MT_SUBMENU, "VERSION", version_items },
  { MT_CANCEL, S_LARROW" BACK", NULL },
  { MT_NONE, NULL, NULL }
};

static const menuitem_t menu_trace_style[] = {
  { MT_SUBMENU, "TRACE VIEW", menu_format },
  { MT_SUBMENU, "TRACE SCALE", menu_scale },
  { MT_CALLBACK, "\2FULL\0RESOLUTION", menu_native_plot_cb },
  { MT_SUBMENU, "THEME", theme_items },
  { MT_CANCEL, S_LARROW" BACK", NULL },
  { MT_NONE, NULL, NULL }
};

static const menuitem_t menu_trace_sweep[] = {
  { MT_SUBMENU, "RANGE", menu_stimulus },
  { MT_SUBMENU, "MARKERS", menu_marker },
  { MT_CANCEL, S_LARROW" BACK", NULL },
  { MT_NONE, NULL, NULL }
};

const menuitem_t menu_top[] = {
  { MT_SUBMENU, "MODE", menu_display },
  { MT_SUBMENU, "SWEEP", menu_trace_sweep },
  { MT_SUBMENU, "STYLE", menu_trace_style },
  { MT_SUBMENU, "SYSTEM", menu_system },
  { MT_CLOSE, "CLOSE", NULL },
  { MT_NONE, NULL, NULL }
};

#define MENU_STACK_DEPTH_MAX 6
#define MENU_ROW_HEIGHT 29
#define MENU_MAX_ROWS 10
uint8_t menu_current_level = 0;
const menuitem_t *menu_stack[MENU_STACK_DEPTH_MAX] = { menu_top };
static void ensure_selection(void);
#include "antenna_menu.inc"

/* Menu dimensions use half-resolution touch coordinates. */
static int menu_row_height(const menuitem_t *menu)
{
  if(menu==antenna_count_items)return 24;
  if(menu==antenna_manual_items || menu==antenna_remove_items)return 26;
  return MENU_ROW_HEIGHT;
}

static void
ensure_selection(void)
{
  const menuitem_t *menu = menu_stack[menu_current_level];
  int i;
  for (i = 0; menu[i].type != MT_NONE; i++)
    ;
  if (selection >= i)
    selection = i-1;
  while(menu_disabled(menu,selection))selection++;
}

static void menu_move_back(void)
{
  if (menu_current_level == 0) {
    ui_mode_normal();
    return;
  }
  menu_current_level--;
  ensure_selection();
  draw_menu();
}

static void menu_push_submenu(const menuitem_t *submenu)
{
  if (menu_current_level >= MENU_STACK_DEPTH_MAX - 1)
    return;
  tapped_band = -1;
  menu_stack[++menu_current_level] = submenu;
  ensure_selection();
  draw_menu();
}

/*
static void menu_move_top(void)
{
  if (menu_current_level == 0)
    return;
  menu_current_level = 0;
  ensure_selection();
  draw_menu();
}
*/

void menu_invoke(int item)
{
  const menuitem_t *menu = menu_stack[menu_current_level];
  menu = &menu[item];

  switch (menu->type) {
  case MT_NONE:
  case MT_BLANK:
  case MT_CLOSE:
    ui_mode_normal();
    break;

  case MT_CANCEL:
#ifndef NANOVNA_CAL_STORAGE_READONLY
    if(creating_master && menu_stack[menu_current_level]==menu_cal_step){
      extern void master_discard(void);
      master_discard();
      creating_master=0;
    }
#endif
    menu_move_back();
    break;

  case MT_CALLBACK: {
    menuaction_cb_t cb = (menuaction_cb_t)menu->reference;
    if (cb == NULL)
      return;
    (*cb)(item);
    break;
  }

  case MT_SUBMENU:
    menu_push_submenu((const menuitem_t*)menu->reference);
    break;
  }
}

#define KP_X(x) (6+((KEY_WIDTH+KEY_GAP)/2)*(x))
#define KP_Y(y) (42+((KEY_HEIGHT+KEY_GAP)/2)*(y))

#define KP_PERIOD 10
#define KP_MINUS 11
#define KP_X1 12
#define KP_K 13
#define KP_M 14
#define KP_G 15
#define KP_BS 16
#define KP_INF 17
#define KP_DB 18
#define KP_UP 19
#define KP_DOWN 20
#define KP_CLOSE 21
static uint8_t replace_entry;
static char entry_error[48];

typedef struct {
  uint16_t x, y;
  int8_t c;
} keypads_t;

const keypads_t *keypads;
uint8_t keypads_last_index;

const keypads_t keypads_freq[] = {
  { KP_X(1), KP_Y(3), KP_PERIOD },
  { KP_X(0), KP_Y(3), 0 },
  { KP_X(0), KP_Y(2), 1 },
  { KP_X(1), KP_Y(2), 2 },
  { KP_X(2), KP_Y(2), 3 },
  { KP_X(0), KP_Y(1), 4 },
  { KP_X(1), KP_Y(1), 5 },
  { KP_X(2), KP_Y(1), 6 },
  { KP_X(0), KP_Y(0), 7 },
  { KP_X(1), KP_Y(0), 8 },
  { KP_X(2), KP_Y(0), 9 },
  { KP_X(2), 30, KP_G },
  { KP_X(1), 30, KP_M },
  { KP_X(0), 30, KP_K },
  { KP_X(3), KP_Y(2), KP_X1 },
  { KP_X(2), KP_Y(3), KP_BS },
  { KP_X(3), KP_Y(0), KP_UP }, { KP_X(3), KP_Y(1), KP_DOWN },
  { KP_X(3), KP_Y(3), KP_CLOSE },
  { 0, 0, -1 }
};

const keypads_t keypads_scale[] = {
  { KP_X(1), KP_Y(3), KP_PERIOD },
  { KP_X(0), KP_Y(3), 0 },
  { KP_X(0), KP_Y(2), 1 },
  { KP_X(1), KP_Y(2), 2 },
  { KP_X(2), KP_Y(2), 3 },
  { KP_X(0), KP_Y(1), 4 },
  { KP_X(1), KP_Y(1), 5 },
  { KP_X(2), KP_Y(1), 6 },
  { KP_X(0), KP_Y(0), 7 },
  { KP_X(1), KP_Y(0), 8 },
  { KP_X(2), KP_Y(0), 9 },
  { KP_X(3), KP_Y(2), KP_X1 },
  { KP_X(2), KP_Y(3), KP_BS },
  { KP_X(3), KP_Y(0), KP_UP }, { KP_X(3), KP_Y(1), KP_DOWN },
  { KP_X(3), KP_Y(3), KP_CLOSE },
  { 0, 0, -1 }
};

const keypads_t *const keypads_mode_tbl[] = {
  keypads_freq, // start
  keypads_freq, // stop
  keypads_freq, // center
  keypads_freq, // span
  keypads_freq, // cw freq
  keypads_scale, // scale
  keypads_scale, // respos
  keypads_scale, // electrical delay
  keypads_freq,keypads_freq,keypads_freq,keypads_freq,keypads_scale,keypads_freq,keypads_scale,keypads_scale,keypads_freq,keypads_freq
#ifdef NANOVNA_HW32
  ,keypads_scale,keypads_scale
#endif
};

const char *const keypad_mode_label[] = {
  "START", "STOP", "CENTER", "SPAN", "CW FREQ", "SCALE", "REFPOS", "EDELAY", "START", "STOP", "CENTRE", "SPAN", "POINTS", "STEP", "LOWER SWR", "UPPER SWR", "MARKER FREQ", "TEST FREQUENCY"
#ifdef NANOVNA_HW32
  ,"DATE YYYYMMDD","TIME HHMMSS"
#endif
};


/* Four-pixel corner radius on native LCD coordinates. Hit areas stay rectangular. */
static void framed_button(int x,int y,int w,int h,uint16_t fill)
{
  const uint16_t stroke=0x5b0d;
  static const uint8_t outer[]={3,1,1,0};
  static const uint8_t inner[]={0,3,2,1};
  for(int row=0;row<4;row++){
    int cut=outer[row], inset=inner[row];
    for(int side=0;side<2;side++){
      int yy=side?y+h-1-row:y+row;
      nt35510_fill(x+cut,yy,w-2*cut,1,stroke);
      if(row)nt35510_fill(x+inset,yy,w-2*inset,1,fill);
    }
  }
  nt35510_fill(x,y+4,1,h-8,stroke);
  nt35510_fill(x+1,y+4,w-2,h-8,fill);
  nt35510_fill(x+w-1,y+4,1,h-8,stroke);
}

static int keypad_height(int code)
{
  return code>=KP_K && code<=KP_G ? 22 : KEY_HEIGHT;
}

void
draw_keypad(void)
{
  for(int i=0; keypads[i].x; i++){
    int c=keypads[i].c,x=EDITOR_LEFT+keypads[i].x*2,y=EDITOR_TOP+keypads[i].y*2;
    uint16_t bg=i==selection?0x45d0:c>=KP_X1 && c<=KP_G?0x238b:0x21c7;
    const char *caption;
    char digit[2]={(char)('0'+c),0};
    switch(c){
    case KP_X1:caption=keypads==keypads_freq?"OK Hz":"OK";break;
    case KP_K:caption="kHz";break;
    case KP_M:caption="MHz";break;
    case KP_G:caption="GHz";break;
    case KP_PERIOD:caption=".";break;
    case KP_BS:caption="Del";break;
    case KP_CLOSE:caption="Cancel";break;
    case KP_UP:case KP_DOWN:caption="";break;
    default:caption=digit;
    }
    int height=keypad_height(c);
    framed_button(x,y,KEY_WIDTH,height,bg);
    if(c==KP_UP || c==KP_DOWN){
      for(int row=0;row<9;row++)nt35510_fill(x+KEY_WIDTH/2-1-row,y+(c==KP_UP?19+row:28-row),1+2*row,1,0xffff);
    }else nt35510_drawstring(&font_10x20,caption,x+(KEY_WIDTH-10*strlen(caption))/2,y+(height-20)/2,0xffff,bg);
  }
}

void
draw_numeric_area_frame(void)
{
    nt35510_fill_x2(0, 208, LCD_WIDTH, 32, 0xffff);
    #if USE_ILI_LCD
    nt35510_drawstring_5x7_x2(keypad_mode_label[keypad_mode], 10, 220, 0x0000, 0xffff);
    #else
    nt35510_drawstring_5x7(keypad_mode_label[keypad_mode], 10, 220, 0x0000, 0xffff);
    #endif
}

void
draw_numeric_input(const char *buf)
{
  if(ui_mode==UI_KEYPAD){
    nt35510_fill(EDITOR_LEFT+12,EDITOR_TOP+9,EDITOR_WIDTH-24,50,THEME_BACKGROUND);
    char marker_title[20];
    if(keypad_mode==KM_ANT_MARKER)snprintf(marker_title,sizeof marker_title,"M%d FREQUENCY",marker_edit_slot+1);
    nt35510_drawstring(&font_10x20,keypad_mode==KM_ANT_MARKER?marker_title:keypad_mode==KM_ANT_POINTS?"POINTS  (2-501)":keypad_mode_label[keypad_mode],EDITOR_LEFT+14,EDITOR_TOP+10,0xb618,THEME_BACKGROUND);
    char display[16];
    snprintf(display,sizeof display,"%s",buf);
#ifdef NANOVNA_HW32
    if(keypad_mode!=KM_DATE && keypad_mode!=KM_TIME)
#endif
    group_readout(display,sizeof display);
    nt35510_drawstring(&font_12x24,display,EDITOR_LEFT+14,EDITOR_TOP+32,0xffff,THEME_BACKGROUND);
    nt35510_fill(EDITOR_LEFT+12,EDITOR_TOP+295,EDITOR_WIDTH-24,20,THEME_BACKGROUND);
    if(keypad_mode==KM_ANT_POINTS){
      double value=my_atof(buf);
      int valid=value>=2 && value<=mode_point_limit() && value==(unsigned)value;
      unsigned count=valid?(unsigned)value:draft.points;
      if(count>=2){
        nt35510_fill(16,232,(EDITOR_LEFT)-16,112,THEME_BACKGROUND);
        sampling_rows(count,valid);
      }
    }
    if(entry_error[0])nt35510_drawstring(&font_08x15,entry_error,EDITOR_LEFT+14,EDITOR_TOP+297,0xfe8a,THEME_BACKGROUND);
    return;
  }
  int i = 0;
  int x = 64;  // 数字条开始位置
  int focused = FALSE;
  const uint16_t xsim[] = { 0, 0, 8, 0, 0, 8, 0, 0, 0, 0 };
  for (i = 0; i < 10 && buf[i]; i++) {
    uint16_t fg = 0x0000;
    uint16_t bg = 0xffff;
    int c = buf[i];
    if (c == '.')
      c = KP_PERIOD;
    else if (c == '-')
      c = KP_MINUS;
    else if (c >= '0' && c <= '9')
      c = c - '0';
    else
      c = -1;

    if (uistat.digit == 8-i) {
      fg = BRG556(128,255,128);
      focused = TRUE;
      if (uistat.digit_mode)
        bg = 0x0000;
    }

    nt35510_fill_x2(x,212,20,24,bg);
    if(c>=0 || focused){
      char glyph[2]={c==KP_PERIOD?'.':c==KP_MINUS?'-':c<0?'0':(char)('0'+c),0};
      menu_text_at(glyph,x*2+10,430,fg,bg,32);
    }
    x += 20;
    if (xsim[i] > 0) {
      //nt35510_fill_x2(x, 208+4, xsim[i], 20, bg);
      x += xsim[i];
    }
  }
}

static int
menu_is_multiline(const char *label, const char **l1, const char **l2)
{
  if (label[0] != '\2')
    return FALSE;

  *l1 = &label[1];
  *l2 = &label[1] + strlen(&label[1]) + 1;
  return TRUE;
}

static void
menu_item_modify_attribute(const menuitem_t *menu, int item,
                           uint16_t *fg, uint16_t *bg)
{
  if (menu == menu_calop) {
    if (item<5 && (cal_captured & (1u<<cal_order[item]))) {
      *bg = 0x0000;
      *fg = 0xffff;
    }
  } else if (menu == menu_stimulus) {
    if (item == 5 /* PAUSE */ && !sweep_enabled) {
      *bg = 0x0000;
      *fg = 0xffff;
    }
  } else if ((menu == menu_marker_search && item == SEARCH_TRACKING && marker_tracking) ||
             (menu == menu_marker && item == 4 && marker_delta) ||
             (menu == menu_smith_value && item == smith_value_format)) {
    *bg = 0x0000;
    *fg = 0xffff;
  } else if (menu[item].reference == menu_native_plot_cb && NATIVE_PLOT) {
    *bg = 0;
    *fg = 0xffff;
  } else if (menu == menu_cal) {
    if (item == 2 /* CORRECTION */ && (cal_status & CALSTAT_APPLY)) {
      *bg = 0x0000;
      *fg = 0xffff;
    }
  }
}

/* One size per button, including both lines of multiline captions. */
enum { MENU_MEDIUM=26, MENU_SMALL=20, MENU_AUTO_MARKER=22 };

static int caption_width(const char *text,int size)
{
  if(*text==S_LARROW[0] || *text==S_RARROW[0])
    return 20+menu_width_at(text+1,size);
  return menu_width_at(text,size);
}

static void draw_menu_label(const char *text,int cx,int cy,uint16_t fg,uint16_t bg,int size)
{
  int x=cx-caption_width(text,size)/2;
  if(*text==S_LARROW[0] || *text==S_RARROW[0]){
    int left=*text++==S_LARROW[0];
    for(int dy=-9;dy<=9;dy++){
      int inset=2*abs(dy);
      nt35510_fill(x+(left?inset:0),cy+dy,19-inset,1,fg);
    }
    x+=20;
  }
  menu_text_at(text,x,cy-size/2,fg,bg,size);
}

static void draw_menu_button(const menuitem_t *menu, int i)
{
  if (i < 0 || i >= MENU_MAX_ROWS || menu[i].type == MT_BLANK) return;
  const char *l1, *l2;
  int left=PLOT_RIGHT_OPEN;
  int width=PANEL_MENU_WIDTH;
  int row=menu_row_height(menu);
  int top=2*row*i;
  uint16_t bg = config.menu_normal_color;
  uint16_t fg = 0x0000;
  // focus only in MENU mode but not in KEYPAD mode
  if (ui_mode == UI_MENU && i == selection)
    bg = config.menu_active_color;
  menu_item_modify_attribute(menu, i, &fg, &bg);
  int brightness_selected=menu==menu_brightness && (unsigned)i<sizeof brightness_levels &&
    config.brightness==brightness_levels[i];
  if (antenna_active() || menu==menu_brightness){
    int chosen=brightness_selected || (menu[i].reference==toggle_table && marker_table) || (menu[i].reference==toggle_ham && highlight_ham) ||
        (menu==antenna_kind_items && i==antenna_auto_kind) ||
        (menu==antenna_line_items && (i==antenna_sinc || i==LINE_WIDTH_FIRST+antenna_thin)) ||
        (menu==antenna_count_items && i==antenna_auto_count);
    fg=chosen?0xfe8a:0xffff;
    bg=(ui_mode==UI_MENU && i==selection)?0x43a9:0x21c9;
  }
  if (config.light_theme == THEME_LIGHT) {
    /* Use paired menu colours even when a saved setup supplies custom colours. */
    int checked = fg == 0xfe8a || (fg == 0xffff && bg == 0);
    fg = checked ? 0xfe8a : 0xffff;
    bg = (ui_mode == UI_MENU && i == selection) ? 0x43a9 : 0x21c9;
  }
  if(menu==antenna_scale_items){
    int preset=0;
    if(antenna_scale){
      preset=1;
      while(preset<(int)sizeof scales && (antenna_low!=10 || antenna_high!=10u*scales[preset]))preset++;
    }
    if(i==preset)fg=0xfe8a;
  }
  if(menu==vna_view_items && i==(trace[uistat.current_trace].type==TRC_PHASE))fg=0xfe8a;
  if(menu==menu_channel && i==trace[uistat.current_trace].channel)fg=0xfe8a;
  if(menu==lcr_items && ((i==1 && lcr_hz==100000) || (i==2 && lcr_hz==1000000) ||
                         (i==3 && lcr_hz==10000000)))fg=0xfe8a;
  if (menu == theme_items && i == config.light_theme) fg = 0xfe8a;
  if(i<MARKER_COUNT && (menu==antenna_manual_items || menu==antenna_remove_items))fg=antenna_marker_colors[i];
  if(menu_disabled(menu,i)){fg=0x8410;bg=THEME_BACKGROUND;}
  framed_button(left+1,top+1,width-2,row*2-2,bg);
  if(brightness_selected)nt35510_fill(left+8,top+16,4,24,fg);
  const char *caption=menu[i].label;
  if(menu==menu_cal && i==5){
    caption=cal_auto_interpolate==AUTO_CAL_MASTER && instrument_mode<=MODE_SMITH?
      "\2AUTO CAL\0MASTER":cal_auto_interpolate?"\2AUTO CAL\0SLOTS":"\2AUTO CAL\0OFF";
    if(cal_auto_interpolate)fg=0x67d2;
  }
  if(menu==cal_sources && i==(cal_auto_interpolate==AUTO_CAL_MASTER && instrument_mode==MODE_VNA?
      AUTO_CAL_SLOTS:cal_auto_interpolate))fg=0x67d2;
  if(menu[i].reference==generator_output){
    caption=sweep_enabled?"\2STOP\0OUTPUT":"\2START\0OUTPUT";
    fg=sweep_enabled?0xf986:0x67d2;
  }
  if(menu==lcr_items && i==6)caption=lcr_running?"PAUSE":"RUN";
  char marker_label[12];
  int m=-1;
  if(menu==antenna_kind_items && i==3)m=active_marker;
  if(menu==marker_edit_items && i==1)m=marker_edit_slot;
  if(menu==antenna_manual_items && i<MARKER_COUNT && antenna_marker_is_auto(i))m=i;
  if(m>=0){
    const char *action=menu==antenna_manual_items?"PIN":antenna_marker_is_auto(m)?"MANUAL":"AUTO";
    snprintf(marker_label,sizeof marker_label,"%s M%d",action,m+1);
    caption=marker_label;
  }
  if(menu==baseline_items && i==1)caption=zero_modes && mode_ref_matches()?"ZERO OFF":"ZERO ON";
  if(menu==antenna_line_items && i==1 && instrument_mode!=MODE_SWR)caption="SMOOTH";
  if(menu==antenna_ref_actions && i<(int)sizeof ref_menu_action && ref_menu_action[i]==REF_TOGGLE && antenna_ref_action_ready(ref_slot,REF_TOGGLE))
    caption=antenna_ref_visible(ref_slot)?"HIDE":"SHOW";
  int center_x=left+width/2;
  int center_y=top+row-2;
  if(menu==menu_stimulus && i==5){
    draw_sweep_icon(center_x,center_y,12,sweep_enabled,nt35510_fill);
    return;
  }
  int two_lines=menu_is_multiline(caption,&l1,&l2);
  if(!two_lines)l1=caption;
  int room=width-8;
  int size=MENU_MEDIUM;
  if(caption_width(l1,size)>room || (two_lines && caption_width(l2,size)>room))
    size=MENU_SMALL;
  if(menu==antenna_marker_items && menu[i].reference==antenna_count_items)
    size=MENU_AUTO_MARKER;
  draw_menu_label(l1,center_x,center_y-(two_lines?12:0),fg,bg,size);
  if(two_lines)draw_menu_label(l2,center_x,center_y+12,fg,bg,size);
}

static void draw_menu_buttons(const menuitem_t *menu)
{
  for (int i = 0; i < MENU_MAX_ROWS && menu[i].type != MT_NONE; i++)
    draw_menu_button(menu, i);
}

static void focus_menu_item(const menuitem_t *menu, int next)
{
  int previous = selection;
  selection = next;
  if (previous != next) {
    draw_menu_button(menu, previous);
    draw_menu_button(menu, next);
  }
}

static void touch_wait_stable_release(void)
{
  /* A resistive contact can briefly drop out while the stylus is held. */
  unsigned quiet = 0;
  while (quiet < 2) {
    int event = touch_check();
    quiet = event == EVT_TOUCH_RELEASED || event == EVT_TOUCH_NONE ? quiet + 1 : 0;
  }
}

void
menu_select_touch(int i)
{
  const menuitem_t *menu = menu_stack[menu_current_level];
  if(menu_disabled(menu,i)){touch_wait_release();return;}
  if ((menu == antenna_draft_bands || menu == menu_amateur_bands) &&
      menu[i].type == MT_CALLBACK) {
    int confirmed = tapped_band == i;
    tapped_band = i;
    focus_menu_item(menu, i);
    touch_wait_stable_release();
    if (confirmed) {
      tapped_band = -1;
      if (menu == antenna_draft_bands) {
        draft_band(i);
      } else menu_invoke(i);
    }
    return;
  }
  tapped_band=-1;
  focus_menu_item(menu_stack[menu_current_level], i);
  touch_wait_release();
  selection = -1;
  menu_invoke(i);
}

static int marker_footer_hit(int x,int y)
{
  return instrument_mode<MODE_CW && x<FREQUENCY_LABEL_X && y>=MARKER_READOUT_HIT_TOP &&
    active_marker>=0 && active_marker<MARKER_COUNT && antenna_marker_bank()[active_marker].enabled;
}

void
menu_apply_touch(void)
{
  int touch_x, touch_y;
  const menuitem_t *menu = menu_stack[menu_current_level];
  int i;

  touch_position(&touch_x, &touch_y);
  if(menu==view_items && touch_x*2<PLOT_RIGHT_OPEN && touch_y*2>=TRACE_VIEW_TOP-4 && touch_y*2<=TRACE_VIEW_BOTTOM+4){
    trace_pick(touch_x*2,touch_y*2);
    touch_wait_release();
    draw_menu();
    return;
  }
  if(antenna_active() && !antenna_panel_open() && !cal_guide_open() && marker_footer_hit(touch_x*2,touch_y*2)){
    enter_menu(antenna_marker_items);
    touch_wait_stable_release();
    return;
  }
  if((menu==antenna_marker_items || menu==antenna_kind_items) && touch_x*2<PLOT_RIGHT_OPEN && touch_y*2>=54 && touch_y*2<54+42*MARKER_COUNT){
    int m=(touch_y*2-54)/42;
    if(m<MARKER_COUNT && antenna_marker_bank()[m].enabled){
      previous_marker=active_marker;active_marker=m;
      touch_wait_release();draw_marker_rows(0);return;
    }
  }
  for (i = 0; i < MENU_MAX_ROWS; i++) {
    if (menu[i].type == MT_NONE)
      break;
    if (menu[i].type == MT_BLANK) 
      continue;
    int row=menu_row_height(menu);
    int y = row*i;
    if ((y<=touch_y && touch_y<y+row && LCD_WIDTH-60<touch_x)) {
      menu_select_touch(i);
      return;
    }
  }

  touch_wait_release();
  ui_mode_normal();
}

void
draw_menu(void)
{
  erase_menu_buttons();
  draw_antenna_panel();
  const menuitem_t *menu=menu_stack[menu_current_level];
  draw_menu_buttons(menu);
  if(menu==menu_brightness && !memchr(brightness_levels,config.brightness,sizeof brightness_levels)){
    char buf[20];
    snprintf(buf,sizeof buf,"Current %u%%",config.brightness);
    menu_text_at(buf,PLOT_RIGHT_OPEN+7,354,0xfe8a,0,20);
  }
}

void
erase_menu_buttons(void)
{
  nt35510_fill(PLOT_RIGHT_OPEN,0,PANEL_MENU_WIDTH,PANEL_HEIGHT,0);
}

void
erase_numeric_input(void)
{
  uint16_t bg = 0;
  nt35510_fill_x2(0, LCD_HEIGHT-32, LCD_WIDTH, 32, bg);
}

void
leave_ui_mode()
{
  if (ui_mode == UI_MENU) {
    request_to_draw_cells_behind_menu();
    erase_menu_buttons();
  } else if (ui_mode == UI_NUMERIC) {
    request_to_draw_cells_behind_numeric_input();
    erase_numeric_input();
    draw_frequencies();
  }
}

void
fetch_numeric_target(void)
{
  switch (keypad_mode) {
  case KM_START:
    uistat.value = get_sweep_frequency(ST_START);
    break;
  case KM_STOP:
    uistat.value = get_sweep_frequency(ST_STOP);
    break;
  case KM_CENTER:
    uistat.value = get_sweep_frequency(ST_CENTER);
    break;
  case KM_SPAN:
    uistat.value = get_sweep_frequency(ST_SPAN);
    break;
  case KM_CW:
    uistat.value = get_sweep_frequency(ST_CW);
    break;
  case KM_SCALE:
    uistat.value = get_trace_scale(uistat.current_trace) * 1000;
    break;
  case KM_REFPOS:
    uistat.value = get_trace_refpos(uistat.current_trace) * 1000;
    break;
  case KM_EDELAY:
    uistat.value = get_electrical_delay();
    break;
  }
}

void set_numeric_value(void)
{
  switch (keypad_mode) {
  case KM_START:
    set_sweep_frequency(ST_START, uistat.value);
    break;
  case KM_STOP:
    set_sweep_frequency(ST_STOP, uistat.value);
    break;
  case KM_CENTER:
    set_sweep_frequency(ST_CENTER, uistat.value);
    break;
  case KM_SPAN:
    set_sweep_frequency(ST_SPAN, uistat.value);
    break;
  case KM_CW:
    set_sweep_frequency(ST_CW, uistat.value);
    break;
  case KM_SCALE:
    set_trace_scale(uistat.current_trace, uistat.value / 1000.0);
    break;
  case KM_REFPOS:
    set_trace_refpos(uistat.current_trace, uistat.value / 1000.0);
    break;
  case KM_EDELAY:
    set_electrical_delay(uistat.value);
    break;
  }
}

void
draw_numeric_area(void)
{
  char buf[10];
  chsnprintf(buf, sizeof buf, "%9d", uistat.value);
  draw_numeric_input(buf);
}


static void show_current_menu(void)
{
  ui_mode = UI_MENU;
  /* narrowen plotting area */
#if USE_ILI_LCD
  area_width = AREA_WIDTH_NORMAL - (64-8);
#else
  // 有效的刷新面积减去按钮的宽度
  area_width = AREA_WIDTH_MENU;
#endif
  area_height = HEIGHT;
  ensure_selection();
  draw_menu();
}

/* Bind the meter before mode_output runs. Draw after the boot splash. */
void lcr_restore(uint32_t state)
{
  unsigned hz=state&0x7fffffffu;
  lcr_hz=hz>=START_MIN && hz<=LCR_MAX?hz:1000000;
  fixture_recall();
  if(!(state>>31))return;
  menu_stack[0]=menu_display;
  menu_stack[1]=menu_utilities;
  menu_stack[2]=lcr_items;
  menu_current_level=2;
  selection=-1;
  ui_mode=UI_MENU;
  lcr_running=1;
}

static void enter_menu(const menuitem_t *submenu)
{
  if (ui_mode == UI_MENU && !submenu)
    return;

  menu_current_level = 0;
  menu_stack[0] = submenu ? submenu : mode_menu();
  if (submenu) {
    tapped_band = -1;
    selection = -1;
  }
  show_current_menu();
}

void ui_mode_menu(void)
{
  enter_menu(NULL);
}

void
ui_mode_numeric(int _keypad_mode)
{
  if (ui_mode == UI_NUMERIC) 
    return;

  leave_ui_mode();
  
  // keypads array
  keypad_mode = _keypad_mode;
  ui_mode = UI_NUMERIC;
  area_width = AREA_WIDTH_NORMAL;
  area_height = LCD_HEIGHT-32;//HEIGHT - 32;

  draw_numeric_area_frame();
  fetch_numeric_target();
  draw_numeric_area();
}

void
ui_mode_keypad(int _keypad_mode)
{
  if (ui_mode == UI_KEYPAD) 
    return;

  // keypads array
  keypad_mode = _keypad_mode;
  keypads = keypads_mode_tbl[_keypad_mode];
  int i;
  for (i = 0; keypads[i+1].c >= 0; i++)
    ;
  keypads_last_index = i;

  ui_mode = UI_KEYPAD;
#if USE_ILI_LCD
  area_width = AREA_WIDTH_NORMAL - (64-8);
#else
  area_width = AREA_WIDTH_MENU;
#endif
  area_height = HEIGHT - 32;
  unsigned span=draft.hi-draft.lo;
  uint32_t initial=0;
  switch(keypad_mode){
  case KM_ANT_START:initial=draft.lo;break;
  case KM_ANT_STOP:initial=draft.hi;break;
  case KM_ANT_CENTER:initial=draft.lo+span/2;break;
  case KM_ANT_SPAN:initial=span;break;
#ifdef NANOVNA_HW32
  case KM_DATE:initial=clock_edit.date;break;
  case KM_TIME:initial=clock_edit.time;break;
#endif
  case KM_LCR:initial=lcr_hz;break;
  case KM_ANT_MARKER:{
    marker_t *m=&antenna_marker_bank()[marker_edit_slot];
    initial=m->enabled?m->frequency:antenna_frequency(antenna_points()/2);
    break;
  }
  case KM_ANT_POINTS:initial=draft.points;break;
  case KM_ANT_STEP:initial=draft.points>1?(span+draft.points-2)/(draft.points-1):0;break;
  case KM_ANT_LOW:initial=antenna_low;break;
  case KM_ANT_HIGH:initial=antenna_high;break;
  default:fetch_numeric_target();initial=uistat.value;break;
  }
  if(keypad_mode==KM_ANT_LOW || keypad_mode==KM_ANT_HIGH)
    snprintf(kp_buf,sizeof kp_buf,"%u.%u",initial/10,initial%10);
  else if(keypad_mode==KM_SCALE || keypad_mode==KM_REFPOS)
    snprintf(kp_buf,sizeof kp_buf,"%d.%03u",uistat.value/1000,(unsigned)abs(uistat.value%1000));
#ifdef NANOVNA_HW32
  else if(keypad_mode==KM_TIME)snprintf(kp_buf,sizeof kp_buf,"%06u",initial);
#endif
  else if(keypad_mode==KM_EDELAY)snprintf(kp_buf,sizeof kp_buf,"%d",uistat.value);
  else snprintf(kp_buf,sizeof kp_buf,"%u",initial);
  kp_index=strlen(kp_buf);replace_entry=1;entry_error[0]=0;
  if(keypad_mode==KM_ANT_POINTS || keypad_mode==KM_ANT_STEP)
    nt35510_fill(EDITOR_LEFT,0,PANEL_WIDTH-EDITOR_LEFT,PANEL_HEIGHT,THEME_BACKGROUND);
  framed_button(EDITOR_LEFT,EDITOR_TOP,EDITOR_WIDTH,EDITOR_HEIGHT,THEME_BACKGROUND);
  draw_keypad();
  draw_numeric_input(kp_buf);
}

void
ui_mode_normal(void)
{
  if (ui_mode == UI_NORMAL) 
    return;

  area_width = AREA_WIDTH_NORMAL;
  area_height = HEIGHT;
  leave_ui_mode();
  ui_mode = UI_NORMAL;
  antenna_invalidate();
}

/* Preserve the legacy numeric editor's own long-press actions. */
static int screenshot_press(void)
{
#ifndef NANOVNA_CAL_STORAGE_READONLY
  const menuitem_t *menu=menu_stack[menu_current_level];
  if(ui_mode==UI_MENU && (menu==menu_scale || menu==menu_stimulus))return 0;
  if(btn_wait_release()==EVT_BUTTON_DOWN_LONG){
    extern int screenshot_save(void);
    if(!screenshot_save()){beep_open(65);chThdSleepMilliseconds(150);}
    beep_open(85);
    return 1;
  }
#endif
  return 0;
}

void
ui_process_normal(void)
{
  int status = btn_check();
  if (status != 0) {
    if (status & EVT_BUTTON_SINGLE_CLICK) {
      if(screenshot_press())return;
      ui_mode_menu();
    } else {
      do {
        if (active_marker >= 0 && antenna_marker_bank()[active_marker].enabled && !antenna_marker_is_auto(active_marker)) {
          if ((status & EVT_DOWN) && antenna_marker_bank()[active_marker].index > 0) {
            antenna_marker_bank()[active_marker].index--;
            antenna_marker_bank()[active_marker].frequency = antenna_frequency(antenna_marker_bank()[active_marker].index);
            redraw_marker(active_marker, FALSE);
          }
          if ((status & EVT_UP) && antenna_marker_bank()[active_marker].index < antenna_points() - 1) {
            antenna_marker_bank()[active_marker].index++;
            antenna_marker_bank()[active_marker].frequency = antenna_frequency(antenna_marker_bank()[active_marker].index);
            redraw_marker(active_marker, FALSE);
          }
        }
        status = btn_wait_release();
      } while (status != 0);
      if (active_marker >= 0)
        redraw_marker(active_marker, TRUE);
    }
  }
}

void
ui_process_menu(void)
{
  int status = btn_check();
  if(status)tapped_band=-1;
  if (status != 0) {
    if (status & EVT_BUTTON_SINGLE_CLICK) {
      if(screenshot_press())return;
      if (selection < 0) {
        const menuitem_t *menu=menu_stack[menu_current_level];
        int first=0;
        while(menu_disabled(menu,first))first++;
        focus_menu_item(menu,first);
      } else {
        menu_invoke(selection);
      }
    } else {
      do {
        if (status & (EVT_UP | EVT_DOWN)) {
          const menuitem_t *menu = menu_stack[menu_current_level];
          int count = 0;
          while (menu[count].type != MT_NONE) count++;
          if (count) {
            int next=selection;
            do {
              if (status & EVT_UP) next=next+1<count ? next+1 : 0;
              else next=next>0 ? next-1 : count-1;
            } while(menu_disabled(menu,next));
            focus_menu_item(menu, next);
          }
        }
        status = btn_wait_release();
      } while (status != 0);
    }
  }
}

/* 数字条间隔 20 20 20 8 20 20 20 8 20 20 20 20 */
uint16_t
get_postion(uint8_t d)
{
  switch(d)
  {
  case 0:
    return 64;
  case 1:
    return 84;
  case 2:
    return 104;
  case 3:
    return 132;
  case 4:
    return 152;
  case 5:
    return 172;
  case 6:
    return 200;
  case 7:
    return 220;
  case 8:
    return 240;
  case 9:
    return 260;
  default:
    return 64;
  }
}

int
keypad_click(int key) 
{
  if(key<0 || key>keypads_last_index)return KP_CONTINUE;
  int c = keypads[key].c;
  entry_error[0]=0;
  if(c==KP_CLOSE)return KP_CANCEL;
  if(c==KP_UP || c==KP_DOWN){
    const char *dot=strchr(kp_buf,'.');
    unsigned decimals=dot?strlen(dot+1):0;
    if(decimals>6)decimals=6;
    unsigned unit=1;
    for(unsigned i=0;i<decimals;i++)unit*=10;
    double raw=my_atof(kp_buf)*unit;
    if(raw<0 || raw>4294967293.0)return KP_CONTINUE;
    unsigned n=(unsigned)(raw+0.5);
    unsigned step=keypads==keypads_freq && replace_entry && n>=1000 && !decimals?1000:1;
    if(c==KP_UP)n+=step;else n=n>step?n-step:0;
    char value[24];
    if(decimals)snprintf(value,sizeof value,"%u.%0*u",n/unit,(int)decimals,n%unit);
    else snprintf(value,sizeof value,"%u",n);
    if(strlen(value)<=NUMINPUT_LEN){strcpy(kp_buf,value);kp_index=strlen(value);}
    draw_numeric_input(kp_buf);return KP_CONTINUE;
  }
  if(replace_entry && (c<=9 || c==KP_PERIOD)){kp_buf[0]=0;kp_index=0;}
  if(c<=9 || c==KP_PERIOD || c==KP_BS)replace_entry=0;
  if (c >= KP_X1 && c <= KP_G) {
    int n = c - KP_X1;
    int scale = 1;
    while (n-- > 0)
      scale *= 1000;
    /* numeric input done */
    double value = my_atof(kp_buf) * scale;
    if(keypads==keypads_freq && value>STOP_MAX){
      strcpy(entry_error,"Maximum frequency is 2.7 GHz");draw_numeric_input(kp_buf);return KP_CONTINUE;
    }
    if(keypad_mode>=KM_ANT_START){
      setup_error[0]=0;
      int valid=commit_value(keypad_mode,value);
      if(!valid){
        replace_entry=1;
        const char *message="Value outside supported range";
        if(keypad_mode==KM_ANT_POINTS) message=mode_point_limit()==101?"Enter 2 to 101 whole points":"Enter 2 to 501 whole points";
        if(keypad_mode==KM_LCR)message="10 kHz to 1 GHz";
        if(keypad_mode==KM_ANT_MARKER) message="Enter a frequency within the sweep";
        if(keypad_mode==KM_ANT_STEP) message="Step must be 1 Hz to span";
        if(keypad_mode==KM_ANT_LOW) message="Lower must be below upper";
        if(keypad_mode==KM_ANT_HIGH) message="Upper must be above lower";
        snprintf(entry_error,sizeof entry_error,"%s",setup_error[0]?setup_error:message);
        draw_numeric_input(kp_buf);
        return KP_CONTINUE;
      }
      setup_error[0]=0;
      return KP_DONE;
    }
    switch (keypad_mode) {
    case KM_START:
      set_sweep_frequency(ST_START, (uint32_t)value);
      break;
    case KM_STOP:
      set_sweep_frequency(ST_STOP, (uint32_t)value);
      break;
    case KM_CENTER:
      set_sweep_frequency(ST_CENTER, (uint32_t)value);
      break;
    case KM_SPAN:
      set_sweep_frequency(ST_SPAN, (uint32_t)value);
      break;
    case KM_CW:
      set_sweep_frequency(ST_CW, (uint32_t)value);
      break;
    case KM_SCALE:
      set_trace_scale(uistat.current_trace, (float)value);
      break;
    case KM_REFPOS:
      set_trace_refpos(uistat.current_trace, (float)value);
      break;
    case KM_EDELAY:
      set_electrical_delay((float)value);
      break;
    }

    return KP_DONE;
  } else if (c <= 9 && kp_index < NUMINPUT_LEN)
    kp_buf[kp_index++] = '0' + c;
  else if (c == KP_PERIOD && kp_index < NUMINPUT_LEN) {
    // check period in former input
    int j;
    for (j = 0; j < kp_index && kp_buf[j] != '.'; j++)
      ;
    // append period if there are no period
    if (kp_index == j)
      kp_buf[kp_index++] = '.';
  } else if (c == KP_BS) {
    if (kp_index == 0) {
      return KP_CANCEL;
    }
    --kp_index;

  }
  kp_buf[kp_index] = '\0';
  draw_numeric_input(kp_buf);
  return KP_CONTINUE;
}

int
keypad_apply_touch(void)
{
  int touch_x, touch_y;
  int i = 0;

  touch_position(&touch_x, &touch_y);

  if (touch_x < EDITOR_LEFT/2 || touch_x >= (EDITOR_LEFT+EDITOR_WIDTH)/2 ||
      touch_y < EDITOR_TOP/2 || touch_y >= (EDITOR_TOP+EDITOR_HEIGHT)/2) {
    touch_wait_release();
    return -2; /* Dismiss without applying the edit. */
  }
  touch_x-=EDITOR_LEFT/2; touch_y-=EDITOR_TOP/2;
  while (keypads[i].x) {
    if (keypads[i].x <= touch_x && touch_x < keypads[i].x+KEY_WIDTH/2
        && keypads[i].y <= touch_y && touch_y < keypads[i].y+keypad_height(keypads[i].c)/2) {
      // draw focus
      selection = i;
      draw_keypad();
      touch_wait_release();
      // erase focus
      selection = -1;
      draw_keypad();
      return i;
    }
    i++;
  }
  return -1;
}

/* 数字条间隔 20 20 20 8 20 20 20 8 20 20 20 20 */
uint8_t
get_digit(uint16_t x)
{
  if (x < 84) {
    return 9;
  }
  if (x > 84 && x < 104) {
    return 8;
  }
  if (x > 104 && x < 128) {
    return 7;
  }

  if (x > 128 && x < 152) {
    return 6;
  }
  if (x > 152 && x < 172) {
    return 5;
  }
  if (x > 172 && x < 196) {
    return 4;
  }

  if (x > 196 && x < 220) {
    return 3;
  }
  if (x > 220 && x < 240) {
    return 2;
  }
  return 1;
}

void
numeric_apply_touch(void)
{
  int touch_x, touch_y;
  int i = 0;
  int step;
  touch_position(&touch_x, &touch_y);

  if (touch_y < LCD_HEIGHT-40) {
    ui_mode_normal();
    return;
  }
  
  if (touch_x < 64) {  // 按下左下角，确认输入
    set_numeric_value();
    ui_mode_normal();
    return;
  }
  
  if (touch_x > 64+9*20+8+8) {
    ui_mode_keypad(keypad_mode);  // 按下数字条后部，弹出大键盘
    ui_process_keypad();
    return;
  }
  if (touch_y < LCD_HEIGHT-20) {
    step = 1;
  } else {
    step = -1;
  }
  
  // i = 9 - (touch_x - 64) / 20;
  i = get_digit(touch_x) - 1;
  uistat.digit = i;
  uistat.digit_mode = TRUE;
  for (i = uistat.digit; i > 0; i--)
    step *= 10;
  uistat.value += step;
  draw_numeric_area();
  
  touch_wait_release();
  uistat.digit_mode = FALSE;
  draw_numeric_area();
  
  return;
}

void
ui_process_numeric(void)
{
  int status = btn_check();

  if (status != 0) {
    if (status == EVT_BUTTON_SINGLE_CLICK) {
      status = btn_wait_release();
      if (uistat.digit_mode) {
        if (status & (EVT_BUTTON_SINGLE_CLICK | EVT_BUTTON_DOWN_LONG)) {
          uistat.digit_mode = FALSE;
          draw_numeric_area();
        }
      } else {
        if (status & EVT_BUTTON_DOWN_LONG) {
          uistat.digit_mode = TRUE;
          draw_numeric_area();
        } else if (status & EVT_BUTTON_SINGLE_CLICK) {
          set_numeric_value();
          ui_mode_normal();
        }
      }
    } else {
      do {
        if (uistat.digit_mode) {
          if (status & EVT_DOWN) {
            if (uistat.digit < 8) {
              uistat.digit++;
              draw_numeric_area();
            } else {
              goto exit;
            }
          }
          if (status & EVT_UP) {
            if (uistat.digit > 0) {
              uistat.digit--;
              draw_numeric_area();
            } else {
              goto exit;
            }
          }
        } else {
          int32_t step = 1;
          int n;
          for (n = uistat.digit; n > 0; n--)
            step *= 10;
          if (status & EVT_DOWN) {
            uistat.value += step;
            draw_numeric_area();
          }
          if (status & EVT_UP) {
            uistat.value -= step;
            draw_numeric_area();
          }
        }
        status = btn_wait_release();
      } while (status != 0);
    }
  }

  return;

 exit:
  // cancel operation
  ui_mode_normal();
}

void
ui_process_keypad(void)
{
  int status, result=KP_CONTINUE;

  EXTI->IMR &= ~TP_IRQ_Pin;

  while (TRUE) {
    status = btn_check();
    if (status & (EVT_UP|EVT_DOWN)) {
      int s = status;
      do {
        if (s & EVT_UP) {
          selection--;
          if (selection < 0)
            selection = keypads_last_index;
          draw_keypad();
        }
        if (s & EVT_DOWN) {
          selection++;
          if (keypads[selection].c < 0) {
            // reaches to tail
            selection = 0;
          }
          draw_keypad();
        }
        s = btn_wait_release();
      } while (s != 0);
    }

    if (status == EVT_BUTTON_SINGLE_CLICK) {
      if (selection >= 0 && (result=keypad_click(selection))!=KP_CONTINUE)
        /* exit loop on done or cancel */
        break; 
    }

    status = touch_check();
    if (status == EVT_TOUCH_PRESSED) {
      int key = keypad_apply_touch();
      if (key == -2 || (key >= 0 && (result=keypad_click(key))!=KP_CONTINUE))
        /* exit loop on done or cancel */
        break; 
    }
  }

  /* The native SWR renderer covers the chart and keypad on the next frame. */
  if(!antenna_active())redraw_frame();
  request_to_redraw_grid();
  ui_mode_normal();
  if(keypad_mode>=KM_ANT_START){
    selection=-1;
    show_current_menu();
  }
  //redraw_all();
  touch_start_watchdog();
}

void
ui_process_lever(void)
{
  switch (ui_mode) {
  case UI_NORMAL:
    ui_process_normal();
    break;    
  case UI_MENU:
    ui_process_menu();
    break;    
  case UI_NUMERIC:
    ui_process_numeric();
    break;    
  case UI_KEYPAD:
    ui_process_keypad();
    break;    
  }
}


void drag_marker(int t, int m)
{
  int status;
  /* wait touch release */
  do {
    int touch_x, touch_y;
    int index;
    touch_position(&touch_x, &touch_y);
    touch_x -= OFFSETX - CELLOFFSETX;
    touch_y -= OFFSETY;
    index = instrument_mode==MODE_SMITH?smith_nearest(touch_x*2,touch_y*2):antenna_active() ? (touch_x*2*(antenna_points()-1)+(PANEL_WIDTH-1)/2)/(PANEL_WIDTH-1) : search_nearest_index(touch_x, touch_y, t);
    if (index >= 0 && index<antenna_points() && index!=antenna_marker_bank()[m].index) {
      antenna_marker_bank()[m].index = index;
      antenna_marker_bank()[m].frequency = antenna_frequency(index);
      redraw_marker(m, TRUE);
    }

    status = touch_check();
  } while(status != EVT_TOUCH_RELEASED);
}

static int 
sq_distance(int x0, int y0)
{
  return x0*x0 + y0*y0;
}

/*
=======================================
    拾取标记点
=======================================
*/
int
touch_pickup_marker(void)
{
  int touch_x, touch_y;
  int m, t;
  touch_position(&touch_x, &touch_y);
  touch_x -= OFFSETX - CELLOFFSETX;  // -15
  touch_y -= OFFSETY;  // -0

  if(antenna_active()){
    if(instrument_mode>=MODE_CW || antenna_tags_hidden)return FALSE;
    int picked=antenna_pick_marker(touch_x*2,touch_y*2);
    if(picked>=0){
      previous_marker=active_marker;active_marker=picked;
      antenna_draw();
      if(antenna_marker_is_auto(picked)){touch_wait_release();return TRUE;}
      int origin=touch_x,origin_y=touch_y;
      while(touch_check()!=EVT_TOUCH_RELEASED){
        touch_position(&touch_x,&touch_y);
        if(abs(touch_x-origin)>=4 || (instrument_mode==MODE_SMITH && abs(touch_y-origin_y)>=4)){
          drag_marker(uistat.current_trace,picked);
          break;
        }
      }
      return TRUE;
    }
    return FALSE;
  }
  for (m = 0; m < MARKER_COUNT; m++) {
    if (!antenna_marker_bank()[m].enabled)
      continue;

    for (t = 0; t < 4; t++) {
      int x, y;
      if (!trace[t].enabled)
        continue;

      marker_position(m, t, &x, &y);

      if (sq_distance(x - touch_x, y - touch_y) < 20*20) {  // 直线距离 20像素
        if (active_marker != m) {
          previous_marker = active_marker;
          active_marker = m;
          redraw_marker(active_marker, TRUE);
        }
        // select trace
        uistat.current_trace = t;
        
        // drag marker until release
        if(antenna_marker_is_auto(m)){touch_wait_release();return TRUE;}
        drag_marker(t, m);  // 拖动标记点
        return TRUE;
      }
    }
  }

  return FALSE;
}

void
ui_process_touch(void)
{
  awd_count++;
  EXTI->IMR &= ~TP_IRQ_Pin;

  int status = touch_check();
  if (status == EVT_TOUCH_PRESSED || status == EVT_TOUCH_DOWN) {
    switch (ui_mode) {
    case UI_NORMAL:
      // 是否拖动标记
      if(antenna_active()){
        int x,y;
        touch_position(&x,&y);
        if(x*2>=BATTERY_X && x*2<BATTERY_X+72 && y>=0 && y*2<35){
          enter_menu(version_items);touch_wait_release();break;
        }
        if (x >= 0 && x*2 < ANTENNA_TITLE_RIGHT && y >= 0 && y*2 < ANTENNA_PLOT_TOP) {
          enter_menu(menu_display);
          touch_wait_release();
          break;
        }
        if(instrument_mode<MODE_CW && x*2>=TAG_HIT_LEFT && x*2<MARKERS_HIT_LEFT && y*2>=FOOTER_HIT_TOP && antenna_has_markers()){
          antenna_toggle_tags();
          antenna_draw();
          touch_wait_release();
          break;
        }
        if(instrument_mode<MODE_CW && (marker_footer_hit(x*2,y*2) || (x*2>=MARKERS_HIT_LEFT && y*2>=FOOTER_HIT_TOP))){
          enter_menu(antenna_marker_items);
          touch_wait_stable_release();
          break;
        }
        int legend_x=x*2-(REF_LEGEND_X-REF_LEGEND_PAD);
        if(instrument_mode==MODE_SWR && y>=0 && y*2<SWEEP_BUTTON_HEIGHT && legend_x>=0 && legend_x<2*REF_LEGEND_SPACING){
          int slot=legend_x/REF_LEGEND_SPACING;
          if(antenna_ref_action_ready(slot,REF_TOGGLE)){
            antenna_reference(slot,REF_TOGGLE);
            antenna_draw();
            touch_wait_release();
            break;
          }
        }
        if(x*2>=SWEEP_BUTTON_X && x*2<VIEW_WIDTH && y>=0 && y*2<SWEEP_BUTTON_HEIGHT){
          toggle_sweep();
          antenna_draw();
          touch_wait_release();
          break;
        }
        x*=2; y*=2;
        int frequency_axis = (y>=ANTENNA_PLOT_BOTTOM-2 && y<ANTENNA_PLOT_BOTTOM+18) ||
          (y>=ANTENNA_PLOT_BOTTOM+18 && x>=FREQUENCY_LABEL_X && x<TAG_BUTTON_X);
        int swr_axis = instrument_mode==MODE_SWR && x>=0 && x<38 && y>=ANTENNA_PLOT_TOP && y<ANTENNA_PLOT_BOTTOM-2;
        if(instrument_mode<MODE_CW && (frequency_axis || swr_axis) &&
           (antenna_tags_hidden || antenna_pick_marker(x,y)<0)){
          touch_wait_release();
          if(frequency_axis) init_sweep_draft();
          enter_menu(frequency_axis ? antenna_range_items : antenna_scale_items);
          break;
        }
      }
      if (touch_pickup_marker()) {
        break;
      }
      // 否则打开菜单
      touch_wait_release();

      // switch menu mode
      selection = -1;
      ui_mode_menu();  // 打开菜单
      break;

    case UI_MENU:      // 设置菜单
      if (status == EVT_TOUCH_PRESSED) menu_apply_touch();
      break;

    case UI_NUMERIC:   // 数字条模式
      numeric_apply_touch();
      break;
    }
  }
  touch_start_watchdog();
}

void
ui_process(void)
{
  panel_frame_poll();
  uint32_t irq_state = __get_PRIMASK();
  __disable_irq();
  uint8_t chart_input = ui_mode==UI_NORMAL;
  uint8_t requested = operation_requested;
  if (requested & OP_TOUCH) {
    requested = OP_TOUCH;
    operation_requested &= ~OP_TOUCH;
  }
  __set_PRIMASK(irq_state);
  switch (requested) {
  case OP_LEVER:  // 波轮
    ui_process_lever();
    break;
  case OP_TOUCH:
    current_press.pin = 0; // 触摸
    ui_process_touch();
    break;
  case OP_NONE:
    break;
  }
  /* Coalesce marker detents and chart taps until input settles. */
  session_poll(!requested ? 0 : chart_input && ui_mode==UI_NORMAL ? -1 : 1);
  /*
  if (!CTP_INT_IN()) {
      ui_process_touch();
  }
  */
}

void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
  if ((GPIO_Pin == K_UP_Pin) || 
    (GPIO_Pin == K_PUSH_Pin) || 
    (GPIO_Pin == K_DOWN_Pin))
  {
    button_edge(GPIO_Pin);
    // beep_open(100);
  }

  if (GPIO_Pin == GPIO_PIN_6) {
    operation_requested |= OP_TOUCH;
    g_TP_Irq = 1;
  }
}

void
test_touch(int *x, int *y)
{
  EXTI->IMR &= ~TP_IRQ_Pin;

  *x = touch_measure_x();
  *y = touch_measure_y();

  touch_start_watchdog();
}

void
handle_touch_interrupt(void)
{
  operation_requested |= OP_TOUCH;
}

void
ui_init()
{
  int y = 180, l = 0;
  nt35510_drawstring_x2(&font_12x24, "NanoVNA-F",                        146, 60, BRG556(0,0,255), 0x0000);
  nt35510_drawstring(&font_12x24, "Version: "APP_VERSION,                200,  y, BRG556(0,0,255), 0x0000);
  y += 24;
  nt35510_drawstring(&font_12x24, "https://github.com/flyoob/NanoVNA-F", 200,  y, BRG556(0,0,255), 0x0000);
  y += 24;
  nt35510_drawstring(&font_12x24, "Based on edy555 design",              200,  y, BRG556(0,0,255), 0x0000);
  y += 24;
  nt35510_drawstring(&font_12x24, "https://github.com/ttrftech/NanoVNA", 200,  y, BRG556(0,0,255), 0x0000);

  l = 620/2 - strlen(callsign)*10;
  nt35510_drawstring_x2(&font_10x20, callsign, l ,  y/2 + 36, BRG556(0,255,255), 0x0000);
  if(lcr_open())show_current_menu();
}

#include <math.h>
#include <string.h>
#include "system.h"
#include "cmsis_os.h"
#include "board.h"
#include "nanovna.h"
#include "antenna.h"

#define SWAP(x,y) do { int z=x; x = y; y = z; } while(0)

#define legend plot_workspace.plot.lines

void cell_draw_marker_info(int m, int n, int w, int h);
void draw_frequencies(void);
void frequency_string(char *buf, size_t len, int32_t freq);
void markmap_all_markers(void);

/* indicate dirty cells */
uint16_t markmap[2][8];
uint16_t current_mappage = 0;

int32_t fgrid = 50000000;
int16_t grid_offset;
int16_t grid_width;

int area_width = AREA_WIDTH_NORMAL;
int area_height = HEIGHT;

#define GRID_RECTANGULAR (1<<0)
#define GRID_SMITH       (1<<1)
#define GRID_ADMIT       (1<<2)
#define GRID_POLAR       (1<<3)


#define CELLWIDTH        32
#define CELLHEIGHT       32

/* Store physical coordinates in two halfwords. Logical cells use the
 * upper bits, while native lines retain the low bit of each axis. */
#define trace_index plot_workspace.plot.index
#define PIXEL_X(i) ((int)((i) >> 16))
#define PIXEL_Y(i) ((int)((i) & 0xffff))
#define CELL_X(i) (PIXEL_X(i) >> 1)
#define CELL_Y(i) (PIXEL_Y(i) >> 1)
#define CELL_X0(i) (CELL_X(i) & ~31)
#define CELL_Y0(i) (CELL_Y(i) & ~31)

void update_grid(void)
{
  int32_t gdigit = 100000000; // 100M
  uint32_t fstart, fspan;
  int32_t grid;
  if (frequency1 > 0) {
    fstart = frequency0;
    fspan = frequency1 - frequency0;
  } else {
    fspan = -frequency1;
    fstart = frequency0 - fspan/2;
  }
  
  while (gdigit > 100) {
    grid = 5 * gdigit;
    if (fspan / grid >= 4)
      break;
    grid = 2 * gdigit;
    if (fspan / grid >= 4)
      break;
    grid = gdigit;
    if (fspan / grid >= 4)
      break;
    gdigit /= 10;
  }
  fgrid = grid;

  if (fspan < fgrid) {
    grid_offset = 0;
    grid_width = (WIDTH-1) * 10 / 4;
  } else {
    grid_offset = (int64_t)(WIDTH-1) * (fstart % fgrid) / fspan;
    grid_width = (int64_t)(WIDTH-1) * fgrid * 10 / fspan;
  }

  force_set_markmap();
  if (!session_restoring) draw_frequencies();
}

int
circle_inout(int x, int y, int r)
{
  int d = x*x + y*y - r*r;
  if (d <= -r)
    return 1;
  if (d > r)
    return -1;
  return 0;
}

#if USE_ILI_LCD

#define P_CENTER_X      146
#define P_CENTER_Y      116
#define P_RADIUS        116

#else

#define P_CENTER_X    ((WIDTH-1)/2)
#define P_CENTER_Y      116
#define P_RADIUS        116

#endif

int
polar_grid(int x, int y)
{
  int c = config.grid_color;
  int d;

  // offset to center
  x -= P_CENTER_X;
  y -= P_CENTER_Y;

  // outer circle
  d = circle_inout(x, y, P_RADIUS);
  if (d < 0) return 0;
  if (d == 0) return c;

  // vertical and horizontal axis
  if (x == 0 || y == 0)
    return c;

  d = circle_inout(x, y, P_RADIUS / 5);
  if (d == 0) return c;
  if (d > 0) return 0;

  d = circle_inout(x, y, P_RADIUS * 2 / 5);
  if (d == 0) return c;
  if (d > 0) return 0;

  // cross sloping lines
  if (x == y || x == -y)
    return c;

  d = circle_inout(x, y, P_RADIUS * 3 / 5);
  if (d == 0) return c;
  if (d > 0) return 0;

  d = circle_inout(x, y, P_RADIUS * 4 / 5);
  if (d == 0) return c;
  return 0;
}

/*
 * Constant Resistance circle: (u - r/(r+1))^2 + v^2 = 1/(r+1)^2
 * Constant Reactance circle:  (u - 1)^2 + (v-1/x)^2 = 1/x^2
 */
int
smith_grid(int x, int y)
{
  int c = config.grid_color;
  int d;

  // offset to center
  x -= P_CENTER_X;
  y -= P_CENTER_Y;
  
  // outer circle
  d = circle_inout(x, y, P_RADIUS);
  if (d < 0)
    return 0;
  if (d == 0)
    return c;
  
  // horizontal axis
  if (y == 0)
    return c;

  // shift circle center to right origin
  x -= P_RADIUS;

  // Constant Reactance Circle: 2j : R/2 = 58
  if (circle_inout(x, y+58, 58) == 0)
    return c;
  if (circle_inout(x, y-58, 58) == 0)
    return c;

  // Constant Resistance Circle: 3 : R/4 = 29
  d = circle_inout(x+29, y, 29);
  if (d > 0) return 0;
  if (d == 0) return c;

  // Constant Reactance Circle: 1j : R = 116
  if (circle_inout(x, y+116, 116) == 0)
    return c;
  if (circle_inout(x, y-116, 116) == 0)
    return c;

  // Constant Resistance Circle: 1 : R/2 = 58
  d = circle_inout(x+58, y, 58);
  if (d > 0) return 0;
  if (d == 0) return c;

  // Constant Reactance Circle: 1/2j : R*2 = 232
  if (circle_inout(x, y+232, 232) == 0)
    return c;
  if (circle_inout(x, y-232, 232) == 0)
    return c;

  // Constant Resistance Circle: 1/3 : R*3/4 = 87
  if (circle_inout(x+87, y, 87) == 0)
    return c;
  return 0;
}

int
smith_grid2(int x, int y, float scale)
{
  int c = config.grid_color;
  int d;

  // offset to center
  x -= P_CENTER_X;
  y -= P_CENTER_Y;
  
  // outer circle
  d = circle_inout(x, y, P_RADIUS);
  if (d < 0)
    return 0;
  if (d == 0)
    return c;

  // shift circle center to right origin
  x -= P_RADIUS * scale;

  // Constant Reactance Circle: 2j : R/2 = 58
  if (circle_inout(x, y+58*scale, 58*scale) == 0)
    return c;
  if (circle_inout(x, y-58*scale, 58*scale) == 0)
    return c;
#if 0
  // Constant Resistance Circle: 3 : R/4 = 29
  d = circle_inout(x+29*scale, y, 29*scale);
  if (d > 0) return 0;
  if (d == 0) return c;
  d = circle_inout(x-29*scale, y, 29*scale);
  if (d > 0) return 0;
  if (d == 0) return c;
#endif

  // Constant Reactance Circle: 1j : R = 116
  if (circle_inout(x, y+116*scale, 116*scale) == 0)
    return c;
  if (circle_inout(x, y-116*scale, 116*scale) == 0)
    return c;

  // Constant Resistance Circle: 1 : R/2 = 58
  d = circle_inout(x+58*scale, y, 58*scale);
  if (d > 0) return 0;
  if (d == 0) return c;
  d = circle_inout(x-58*scale, y, 58*scale);
  if (d > 0) return 0;
  if (d == 0) return c;

  // Constant Reactance Circle: 1/2j : R*2 = 232
  if (circle_inout(x, y+232*scale, 232*scale) == 0)
    return c;
  if (circle_inout(x, y-232*scale, 232*scale) == 0)
    return c;

#if 0
  // Constant Resistance Circle: 1/3 : R*3/4 = 87
  d = circle_inout(x+87*scale, y, 87*scale);
  if (d > 0) return 0;
  if (d == 0) return c;
  d = circle_inout(x+87*scale, y, 87*scale);
  if (d > 0) return 0;
  if (d == 0) return c;
#endif

  // Constant Resistance Circle: 0 : R
  d = circle_inout(x+P_RADIUS*scale, y, P_RADIUS*scale);
  if (d > 0) return 0;
  if (d == 0) return c;
  d = circle_inout(x-P_RADIUS*scale, y, P_RADIUS*scale);
  if (d > 0) return 0;
  if (d == 0) return c;

  // Constant Resistance Circle: -1/3 : R*3/2 = 174
  d = circle_inout(x+174*scale, y, 174*scale);
  if (d > 0) return 0;
  if (d == 0) return c;
  d = circle_inout(x-174*scale, y, 174*scale);
  //if (d > 0) return 0;
  if (d == 0) return c;
  return 0;
}


const int cirs[][4] = {
  { 0, 58/2, 58/2, 0 },    // Constant Reactance Circle: 2j : R/2 = 58
  { 29/2, 0, 29/2, 1 },    // Constant Resistance Circle: 3 : R/4 = 29
  { 0, 116/2, 116/2, 0 },  // Constant Reactance Circle: 1j : R = 116
  { 58/2, 0, 58/2, 1 },    // Constant Resistance Circle: 1 : R/2 = 58
  { 0, 232/2, 232/2, 0 },  // Constant Reactance Circle: 1/2j : R*2 = 232
  { 87/2, 0, 87/2, 1 },    // Constant Resistance Circle: 1/3 : R*3/4 = 87
  { 0, 464/2, 464/2, 0 },  // Constant Reactance Circle: 1/4j : R*4 = 464
  { 116/2, 0, 116/2, 1 },  // Constant Resistance Circle: 0 : R
  { 174/2, 0, 174/2, 1 },  // Constant Resistance Circle: -1/3 : R*3/2 = 174
  { 0, 0, 0, 0 } // sentinel
};  

int
smith_grid3(int x, int y)
{
  int c = config.grid_color;
  int d;

  // offset to center
  x -= P_CENTER_X;
  y -= P_CENTER_Y;
  
  // outer circle
  d = circle_inout(x, y, P_RADIUS);
  if (d < 0)
    return 0;
  if (d == 0)
    return c;

  // shift circle center to right origin
  x -= P_RADIUS /2;

  int i;
  for (i = 0; cirs[i][2]; i++) {
    d = circle_inout(x+cirs[i][0], y+cirs[i][1], cirs[i][2]);
    if (d == 0)
      return c;
    if (d > 0 && cirs[i][3])
      return 0;
    d = circle_inout(x-cirs[i][0], y-cirs[i][1], cirs[i][2]);
    if (d == 0)
      return c;
    if (d > 0 && cirs[i][3])
      return 0;
  }
  return 0;
}

#if 0
int
rectangular_grid(int x, int y)
{
  int c = config.grid_color;
  //#define FREQ(x) (((x) * (fspan / 1000) / (WIDTH-1)) * 1000 + fstart)
  //int32_t n = FREQ(x-1) / fgrid;
  //int32_t m = FREQ(x) / fgrid;
  //if ((m - n) > 0)
  //if (((x * 6) % (WIDTH-1)) < 6)
  //if (((x - grid_offset) % grid_width) == 0)
  if (x == 0 || x == WIDTH-1)
    return c;
  if ((y % GRIDY) == 0)
    return c;
  if ((((x + grid_offset) * 10) % grid_width) < 10)
    return c;
  return 0;
}
#endif

int
rectangular_grid_x(int x)
{
  int c = config.grid_color;
  if (x < 0 || x >= WIDTH)
    return 0;
  if (x == 0 || x == WIDTH-1)
    return c;
  if ((((x + grid_offset) * 10) % grid_width) < 10)
    return c;
  return 0;
}

int
rectangular_grid_y(int y)
{
  int c = config.grid_color;
  if (y < 0)
    return 0;
  if ((y % GRIDY) == 0)
    return c;
  return 0;
}

#if 0
int
set_strut_grid(int x)
{
  uint16_t *buf = lcd_buffer;
  int y;

  for (y = 0; y < HEIGHT; y++) {
    int c = rectangular_grid(x, y);
    c |= smith_grid(x, y);
    *buf++ = c;
  }
  return y;
}

void
draw_on_strut(int v0, int d, int color)
{
  int v;
  int v1 = v0 + d;
  if (v0 < 0) v0 = 0;
  if (v1 < 0) v1 = 0;
  if (v0 >= HEIGHT) v0 = HEIGHT-1;
  if (v1 >= HEIGHT) v1 = HEIGHT-1;
  if (v0 == v1) {
    v = v0; d = 2;
  } else if (v0 < v1) {
    v = v0; d = v1 - v0 + 1;
  } else {
    v = v1; d = v0 - v1 + 1;
  }
  while (d-- > 0)
    lcd_buffer[v++] |= color;
}
#endif

/*
 * calculate log10(abs(gamma))
 */ 
float logmag(const float *v)
{
  if (v[0] == 0 && v[1] == 0) {
    return -INFINITY;
  }
  return log10f(v[0]*v[0] + v[1]*v[1]);
}

/*
 * calculate phase[-2:2] of coefficient
 */ 
float phase(const float *v)
{
  return 2 * atan2f(v[1], v[0]) / M_PI;
}

/*
 * calculate abs(gamma)
 */ 
float linear(const float *v)
{
  return hypotf(v[0], v[1]);
}

/*
 * calculate vswr; (1+gamma)/(1-gamma)
 */ 
float swr(const float *v)
{
  float x = sqrtf(v[0]*v[0] + v[1]*v[1]);
  if (x > 1)
    return INFINITY;
  return (1 + x)/(1 - x);
}

#define RADIUS ((HEIGHT-1)/2)
void
cartesian_scale(float re, float im, int *xp, int *yp, float scale, int factor)
{
  const int radius = RADIUS * factor;
  int x = re * radius * scale;
  int y = im * radius * scale;
  if (x < -radius) x = -radius;
  if (y < -radius) y = -radius;
  if (x > radius) x = radius;
  if (y > radius) y = radius;
  *xp = P_CENTER_X*factor + x;
  *yp = (HEIGHT/2)*factor - y;
}

void reflection_impedance(const float coeff[2], float *resistance, float *reactance)
{
  const float re = coeff[0], im = coeff[1];
  const float denominator = (1 - re)*(1 - re) + im*im;
  if (denominator == 0) {
    *resistance = INFINITY;
    *reactance = 0;
    return;
  }
  *resistance = 50 * ((1 + re)*(1 - re) - im*im) / denominator;
  *reactance = 100 * im / denominator;
}

static float phase_step(const float first[2], const float second[2])
{
  const float real = first[0]*second[0] + first[1]*second[1];
  const float imag = first[0]*second[1] - first[1]*second[0];
  if (real == 0 && imag == 0)
    return NAN;
  return atan2f(imag, real);
}

static float group_delay(const float samples[][2], const uint32_t *grid, int count, int index)
{
  const int first = index > 0 ? index - 1 : index;
  const int last = index < count - 1 ? index + 1 : index;
  const uint32_t span = grid[last] - grid[first];
  if (span == 0)
    return NAN;

  // Unwrap each adjacent interval before summing across the central sample.
  float angle = first != index ? phase_step(samples[first], samples[index]) : 0;
  if (last != index)
    angle += phase_step(samples[index], samples[last]);
  return -(1e9f / (2.0f * (float)M_PI)) * angle / span;
}

float trace_value(int type, const float samples[][2], const uint32_t *grid, int count, int index)
{
  const float *coeff = samples[index];
  float resistance, reactance;
  switch (type) {
  case TRC_LOGMAG: return 10 * logmag(coeff);
  case TRC_PHASE: return 90 * phase(coeff);
  case TRC_DELAY: return group_delay(samples, grid, count, index);
  case TRC_SMITH:
  case TRC_POLAR:
  case TRC_LINEAR: return linear(coeff);
  case TRC_SWR: return swr(coeff);
  case TRC_REAL: return coeff[0];
  case TRC_IMAG: return coeff[1];
  case TRC_R:
  case TRC_X:
  case TRC_Z:
  case TRC_Q:
    reflection_impedance(coeff, &resistance, &reactance);
    if (type == TRC_R) return resistance;
    if (type == TRC_X) return reactance;
    if (type == TRC_Z) return hypotf(resistance, reactance);
    if (resistance == 0)
      return reactance == 0 ? NAN : INFINITY;
    return fabsf(reactance / resistance);
  default: return NAN;
  }
}

int trace_find_extremum(int t, int start, int direction, int minimum)
{
  const float (*samples)[2] = measured[trace[t].channel];
  const int type = trace[t].type;
  int best = -1;
  float best_value = 0;
  if (direction == 0) {
    for (int i = 0; i < sweep_points; i++) {
      float value = trace_value(type, samples, frequencies, sweep_points, i);
      if (!isnan(value) && (best < 0 || (minimum ? value < best_value : value > best_value))) {
        best = i;
        best_value = value;
      }
    }
    return best;
  }

  // Return the first local extremum past the starting point, including plateaus.
  float previous = trace_value(type, samples, frequencies, sweep_points, start);
  for (int i = start + direction; i >= 0 && i < sweep_points; i += direction) {
    float value = trace_value(type, samples, frequencies, sweep_points, i);
    if (isnan(value) || isnan(previous)) {
      best = -1;
    } else if (minimum ? value < previous : value > previous) {
      best = i;
    } else if (best >= 0 && (minimum ? value > previous : value < previous)) {
      return best;
    }
    previous = value;
  }
  return -1;
}

static uint32_t trace_into_index(int x, int t, int i, const float samples[][2])
{
  int y;
  int factor = NATIVE_PLOT ? 2 : 1;
  if (trace[t].polar) {
    cartesian_scale(samples[i][0], samples[i][1], &x, &y, 1 / trace[t].scale, factor);
  } else {
    float value = trace_value(trace[t].type, samples, frequencies, sweep_points, i);
    if (trace[t].type == TRC_LINEAR)
      value *= 8; // Preserve the existing full-scale plot.
    if (trace[t].type == TRC_SWR)
      value -= 1;
    float div = 8 - trace[t].refpos;
    if (!isnan(value))
      div -= value / get_trace_scale(t);
    if (div < 0) div = 0;
    if (div > 8) div = 8;
    y = div * (GRIDY * factor);
    if (factor == 2)
      x = i * ((2*WIDTH-1)) / (sweep_points-1);
  }
  if (factor == 1) {
    x *= 2;
    y *= 2;
  }
  return ((uint32_t)(x + 2*CELLOFFSETX) << 16) | (uint16_t)y;
}

int
string_value_with_prefix(char *buf, int len, float val, char unit)
{
  char prefix;
  int n;
  const char *sign = val < 0 ? "-" : "";
  val = fabsf(val);
  if (val < 1e-12) {
    prefix = 'f';
    val *= 1e15;
  } else if (val < 1e-9) {
    prefix = 'p';
    val *= 1e12;
  } else if (val < 1e-6) {
    prefix = 'n';
    val *= 1e9;
  } else if (val < 1e-3) {
    prefix = S_MICRO[0];
    val *= 1e6;
  } else if (val < 1) {
    prefix = 'm';
    val *= 1e3;
  } else if (val < 1e3) {
    prefix = 0;
  } else if (val < 1e6) {
    prefix = 'k';
    val /= 1e3;
  } else if (val < 1e9) {
    prefix = 'M';
    val /= 1e6;
  } else {
    prefix = 'G';
    val /= 1e9;
  }

  if (!isfinite(val))
    return chsnprintf(buf, len, "INF");
  n = chsnprintf(buf, len, "%s%.*f", sign, val < 10 ? 2 : val < 100 ? 1 : 0, val);
  if (n < 0 || n >= len)
    return strlen(buf);
  if (prefix && n + 1 < len)
    buf[n++] = prefix;
  if (unit && n + 1 < len)
    buf[n++] = unit;
  buf[n] = '\0';
  return n;
}


#define PI2 6.283184

static void
smith_value_string(char *buf, int len, const float coeff[2], uint32_t frequency)
{
  if (smith_value_format == SMITH_LIN || smith_value_format == SMITH_LOG) {
    float magnitude = smith_value_format == SMITH_LIN ? linear(coeff) : 10 * logmag(coeff);
    chsnprintf(buf, len, "%.3g %+.0f" S_DEGREE, magnitude, 90 * phase(coeff));
    return;
  }
  if (smith_value_format == SMITH_RE_IM) {
    chsnprintf(buf, len, "%.3g%+.3gj", coeff[0], coeff[1]);
    return;
  }

  float resistance, reactance;
  reflection_impedance(coeff, &resistance, &reactance);
  if (!isfinite(resistance) || !isfinite(reactance)) {
    chsnprintf(buf, len, "OPEN");
    return;
  }
  if (smith_value_format == SMITH_R_X) {
    chsnprintf(buf, len, "%.3g%+.3gj", resistance, reactance);
    return;
  }

  int n = string_value_with_prefix(buf, len, resistance, S_OHM[0]);
  if (n + 1 >= len || frequency == 0)
    return;
  buf[n++] = ' ';
  const int capacitive = reactance < 0;
  const float component = capacitive ? -1 / (PI2 * frequency * reactance)
                                     : reactance / (PI2 * frequency);
  string_value_with_prefix(buf+n, len-n, component, capacitive ? 'F' : 'H');
}

static void
trace_get_value_string(int t, char *buf, int len, int index)
{
  const float (*samples)[2] = measured[trace[t].channel];
  int type = trace[t].type;
  if (type == TRC_SMITH) {
    smith_value_string(buf, len, samples[index], frequencies[index]);
    return;
  }
  if (type == TRC_POLAR) {
    chsnprintf(buf, len, "%.2f %.2fj", samples[index][0], samples[index][1]);
    return;
  }
  const float value = trace_value(type, samples, frequencies, sweep_points, index);
  if (type == TRC_SWR && value > 999) {
    chsnprintf(buf, len, S_INFINITY);
    return;
  }
  if (!isfinite(value)) {
    chsnprintf(buf, len, isnan(value) ? "--" : value < 0 ? "-INF" : "INF");
    return;
  }
  switch (type) {
  case TRC_LOGMAG: chsnprintf(buf, len, "%.2fdB", value); break;
  case TRC_PHASE: chsnprintf(buf, len, "%.2f" S_DEGREE, value); break;
  case TRC_DELAY: chsnprintf(buf, len, "%.2fns", value); break;
  case TRC_R:
  case TRC_X:
  case TRC_Z: chsnprintf(buf, len, "%.2f" S_OHM, value); break;
  default: chsnprintf(buf, len, "%.2f", value); break;
  }
}

void
trace_get_info(int t, char *buf, int len)
{
  const char *type = trc_type_name[trace[t].type];
  switch (trace[t].type) {
  case TRC_LOGMAG:
    chsnprintf(buf, len, "%s %ddB/", type, (int)(trace[t].scale*10));
    break;
  case TRC_PHASE:
    chsnprintf(buf, len, "%s %d" S_DEGREE "/", type, (int)(trace[t].scale*90));
    break;
  case TRC_DELAY:
    chsnprintf(buf, len, "%s %gns/", type, trace[t].scale);
    break;
  case TRC_R:
  case TRC_X:
  case TRC_Z:
    chsnprintf(buf, len, "%s %g" S_OHM "/", type, trace[t].scale);
    break;
  case TRC_REAL:
  case TRC_IMAG:
    chsnprintf(buf, len, "%s %g/", type, trace[t].scale);
    break;
  case TRC_SMITH:
  //case TRC_ADMIT:
    chsnprintf(buf, len, "%s %.1fFS", type, trace[t].scale);
    break;
  case TRC_POLAR:
    chsnprintf(buf, len, "%s %.1fFS", type, trace[t].scale);
    break;
  case TRC_LINEAR:
    chsnprintf(buf, len, "%s %.1f/", type, trace[t].scale);
    break;
  case TRC_SWR:
    chsnprintf(buf, len, "%s %.1f/", type, trace[t].scale);
    break;
  default:
    chsnprintf(buf, len, "%s %.1f/", type, trace[t].scale);
    break;
  }
}

/*
=======================================
    此处标记需要刷新的 CELL
=======================================
*/
static inline void
mark_map(int x, int y)
{
  if (y >= 0 && y < 8 && x >= 0 && x < 16)  // 对应 8*32=256 16*32=512
    markmap[current_mappage][y] |= 1<<x;
}

static inline int
is_mapmarked(int x, int y)
{
  uint16_t bit = 1<<x;
  return (markmap[0][y] & bit) || (markmap[1][y] & bit);
}

static void
swap_markmap(void)
{
  current_mappage = 1 - current_mappage;
}

static inline void
clear_markmap(void)
{
  memset(markmap[current_mappage], 0, sizeof markmap[current_mappage]);
}

void
force_set_markmap(void)
{
  memset(markmap[current_mappage], 0xff, sizeof markmap[current_mappage]);
}

// A changed segment must erase its old pixels as well as paint its new ones.
static void mark_segment(uint32_t a, uint32_t b)
{
  int left = CELL_X(a) >> 5, right = CELL_X(b) >> 5;
  int top = CELL_Y(a) >> 5, bottom = CELL_Y(b) >> 5;
  if (left > right) SWAP(left, right);
  if (top > bottom) SWAP(top, bottom);
  uint16_t columns = ((1u << (right-left+1)) - 1) << left;
  for (int row = top; row <= bottom; row++)
    markmap[current_mappage][row] |= columns;
}

/*
=======================================
    标记要画的点
=======================================
*/
void plot_into_index(float measured[2][SWEEP_POINTS][2])
{
  if(antenna_dense_count)return;
  for (int t = 0; t < TRACES_MAX; t++) {
    if (!trace[t].enabled)
      continue;
    uint32_t old_previous = 0, new_previous = 0;
    int previous_changed = FALSE;
    for (int i = 0; i < sweep_points; i++) {
      uint32_t old = trace_index[t][i];
      int x = i * (WIDTH-1) / (sweep_points-1);
      uint32_t next = trace_into_index(x, t, i, measured[trace[t].channel]);
      int changed = old != next;
      if (i && (changed || previous_changed)) {
        mark_segment(old_previous, old);
        mark_segment(new_previous, next);
      }
      trace_index[t][i] = next;
      old_previous = old;
      new_previous = next;
      previous_changed = changed;
    }
  }
  markmap_all_markers();
}

void
cell_drawline(int w, int h, int x0, int y0, int x1, int y1, int c)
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

    if (dx == 1) {
      if (dy > 0) {
        while (dy-- > 0) {
          if (y0 >= 0 && y0 < h && x0 >= 0 && x0 < w)
            lcd_buffer[y0*w+x0] |= c;
          y0++;
        }
      } else {
        while (dy++ < 0) {
          if (y0 >= 0 && y0 < h && x0 >= 0 && x0 < w)
            lcd_buffer[y0*w+x0] |= c;
          y0--;
        }
      }
      x0++;
    } else {
      while (dx-- > 0) {
        if (y0 >= 0 && y0 < h && x0 >= 0 && x0 < w)
          lcd_buffer[y0*w+x0] |= c;
        x0++;
      }
      y0 += dy;
    }
  }
}

int
search_index_range(int x, int y, uint32_t index[SWEEP_POINTS], int *i0, int *i1)
{
  int i, j;
  int head = 0;
  int tail = sweep_points;
  i = 0;
  x &= 0x03e0;
  y &= 0x03e0;
  while (head < tail) {
    i = (head + tail) / 2;
    if (x < CELL_X0(index[i]))
      tail = i+1;
    else if (x > CELL_X0(index[i]))
      head = i;
    else if (y < CELL_Y0(index[i]))
      tail = i+1;
    else if (y > CELL_Y0(index[i]))
      head = i;
    else
      break;
  }

  if (x != CELL_X0(index[i]) || y != CELL_Y0(index[i]))
    return FALSE;
    
  j = i;
  while (j > 0 && x == CELL_X0(index[j-1]) && y == CELL_Y0(index[j-1]))
    j--;
  *i0 = j;
  j = i;
  while (j < 100 && x == CELL_X0(index[j+1]) && y == CELL_Y0(index[j+1]))
    j++;
  *i1 = j;
  return TRUE;
}

int
search_index_range_x(int x, uint32_t index[SWEEP_POINTS], int *i0, int *i1)
{
  int head = 0, tail = sweep_points;
  x &= 0x03e0;
  while (head < tail) {
    int mid = head + (tail-head)/2;
    if (CELL_X0(index[mid]) < x) head = mid+1;
    else tail = mid;
  }
  int i = head, j;
  if (i == sweep_points || CELL_X0(index[i]) != x) return FALSE;

  j = i;
  while (j > 0 && x == CELL_X0(index[j-1]))
    j--;
  *i0 = j;
  j = i;
  while (j < 100 && x == CELL_X0(index[j+1]))
    j++;
  *i1 = j;
  return TRUE;
}

static void overlay_pixel(int w, int x, int y, uint16_t color)
{
  if (!NATIVE_PLOT) {
    lcd_buffer[y*w+x] = color;
    return;
  }
  int pos = 4*y*w + 2*x;
  lcd_buffer[pos] = lcd_buffer[pos+1] = color;
  lcd_buffer[pos+2*w] = lcd_buffer[pos+2*w+1] = color;
}

static void expand_grid(int w, int h)
{
  for (int y = h-1; y >= 0; y--)
    for (int x = w-1; x >= 0; x--)
      overlay_pixel(w, x, y, lcd_buffer[y*w+x]);
}

static void draw_trace_segment(int t, int i, int x0, int y0, int w, int h)
{
  uint32_t a = trace_index[t][i], b = trace_index[t][i+1];
  int shift = NATIVE_PLOT ? 0 : 1;
  if (NATIVE_PLOT) {
    x0 *= 2;
    y0 *= 2;
    w *= 2;
    h *= 2;
  }
  int x1 = (PIXEL_X(a) >> shift) - x0;
  int y1 = (PIXEL_Y(a) >> shift) - y0;
  int x2 = (PIXEL_X(b) >> shift) - x0;
  int y2 = (PIXEL_Y(b) >> shift) - y0;
  cell_drawline(w, h, x1, y1, x2, y2, config.trace_color[t]);
}

void
draw_refpos(int w, int h, int x, int y, int c)
{
  // draw triangle
  int i, j;
  if (y < -3 || y > 32 + 3)
    return;
  for (j = 0; j < 3; j++) {
    int j0 = 6 - j*2;
    for (i = 0; i < j0; i++) {
      int x0 = x + i-5;
      int y0 = y - j;
      int y1 = y + j;
      if (y0 >= 0 && y0 < h && x0 >= 0 && x0 < w)
        overlay_pixel(w, x0, y0, c);
      if (j != 0 && y1 >= 0 && y1 < h && x0 >= 0 && x0 < w)
        overlay_pixel(w, x0, y1, c);
    }
  }
}


void
cell_draw_refpos(int m, int n, int w, int h)
{
  int x0 = m * CELLWIDTH;
  int y0 = n * CELLHEIGHT;
  int t;
  for (t = 0; t < TRACES_MAX; t++) {
    if (!trace[t].enabled)
      continue;
    if (trace[t].type == TRC_SMITH || trace[t].type == TRC_POLAR)
      continue;
    int x = (CELLOFFSETX < 5 ? 5 : CELLOFFSETX) - x0;
    int y = 8*GRIDY - (int)(trace[t].refpos * GRIDY) - y0;
    if (x > -5 && x < w && y >= -3 && y < h+3)
      draw_refpos(w, h, x, y, config.trace_color[t]);
  }
}

void
draw_marker(int w, int h, int x, int y, int c, int ch, int shift)
{
  int i, j;
  for (j = 10; j >= 0; j--) {
    int j0 = j / 2;
    for (i = -j0; i <= j0; i++) {
      int x0 = x + i + shift*j/10;
      int y0 = y - j;
      int cc = c;
      if (j <= 9 && j > 2 && i >= -1 && i <= 3) {
        uint16_t bits = x5x7_bits[(ch * 7) + (9-j)] << 8;
        if (bits & (0x8000>>(i+1)))
          cc = 0;
      }
      if (y0 >= 0 && y0 < h && x0 >= 0 && x0 < w)
        overlay_pixel(w, x0, y0, cc);
    }
  }
}

void
marker_position(int m, int t, int *x, int *y)
{
  uint32_t index = trace_index[t][markers[m].index];
  *x = CELL_X(index);
  *y = CELL_Y(index);
}

int
search_nearest_index(int x, int y, int t)
{
  uint32_t *index = trace_index[t];
  int min_i = -1;
  int min_d = 1000;
  int i;
  for (i = 0; i < sweep_points; i++) {
    int16_t dx = x - CELL_X(index[i]);
    int16_t dy = y - CELL_Y(index[i]);
    if (dx < 0) dx = -dx;
    if (dy < 0) dy = -dy;
    if (dx > 20 || dy > 20)
      continue;
    int d = dx*dx + dy*dy;
    if (d < min_d) {
      min_d = d;
      min_i = i;
    }
  }

  return min_i;
}

void
cell_draw_markers(int m, int n, int w, int h)
{
  int x0 = m * CELLWIDTH;
  int y0 = n * CELLHEIGHT;
  int t, i;
  for (i = 0; i < MARKER_COUNT; i++) {
    if (!markers[i].enabled)
      continue;
    for (t = 0; t < TRACES_MAX; t++) {
      if (!trace[t].enabled)
        continue;
      uint32_t index = trace_index[t][markers[i].index];
      int x = CELL_X(index) - x0;
      int y = CELL_Y(index) - y0;
      if (x > -6 && x < w+6 && y >= 0 && y < h+12)
      {
        int center = CELL_X(index);
        int right = CELLOFFSETX + WIDTH - 1;
        int shift = center < 5 ? 5-center : center > right-5 ? right-5-center : 0;
        draw_marker(w, h, x, y, config.trace_color[t], '1' + i, shift);
      }
    }
  }
}

void
markmap_marker(int marker)
{
  int t;
  if (!markers[marker].enabled)
    return;
  for (t = 0; t < TRACES_MAX; t++) {
    if (!trace[t].enabled)
      continue;
    uint32_t index = trace_index[t][markers[marker].index];
    int x = CELL_X(index);
    int y = CELL_Y(index);
    int m = x>>5;
    int n = y>>5;
    mark_map(m, n);
    if ((x&31) < 6)
      mark_map(m-1, n);
    if ((x&31) > 32-6)
      mark_map(m+1, n);
    if ((y&31) < 12) {
      mark_map(m, n-1);
      if ((x&31) < 6)
        mark_map(m-1, n-1);
      if ((x&31) > 32-6)
        mark_map(m+1, n-1);
    }
  }
}

void
markmap_all_markers(void)
{
  int i;
  for (i = 0; i < MARKER_COUNT; i++) {
    if (!markers[i].enabled)
      continue;
    markmap_marker(i);
  }
}

/*
=======================================
    把图像信息放到 CELL 中
=======================================
*/
void draw_cell(int m, int n)
{
  int x0 = m * CELLWIDTH;
  int y0 = n * CELLHEIGHT;
  int x0off = x0 - CELLOFFSETX;
  int w = CELLWIDTH;
  int h = CELLHEIGHT;
  int x, y;
  int i0, i1;
  int i;
  int t;

  if (x0off + w > area_width)
    w = area_width - x0off;
  if (y0 + h > area_height)
    h = area_height - y0;
  if (w <= 0 || h <= 0)
    return;

  uint16_t grid_mode = 0;
  for (t = 0; t < TRACES_MAX; t++) { // 共 4 条曲线
    if (!trace[t].enabled)
      continue;

    if (trace[t].type == TRC_SMITH)
      grid_mode |= GRID_SMITH;
    //else if (trace[t].type == TRC_ADMIT)
    //  grid_mode |= GRID_ADMIT;
    else if (trace[t].type == TRC_POLAR)
      grid_mode |= GRID_POLAR;
    else
      grid_mode |= GRID_RECTANGULAR;
  }

  PULSE;
  /* draw grid */
  if (grid_mode & GRID_RECTANGULAR) {
    for (x = 0; x < w; x++) {
      uint16_t c = rectangular_grid_x(x+x0off);
      for (y = 0; y < h; y++)
        lcd_buffer[y * w + x] = c;
    }
    for (y = 0; y < h; y++) {
      uint16_t c = rectangular_grid_y(y+y0);
      for (x = 0; x < w; x++)
        if (x+x0off >= 0 && x+x0off < WIDTH)
          lcd_buffer[y * w + x] |= c;
    }
  } else {
    memset(lcd_buffer, 0, sizeof lcd_buffer);
  }
  if (grid_mode & (GRID_SMITH|GRID_ADMIT|GRID_POLAR)) {
    for (y = 0; y < h; y++) {
      for (x = 0; x < w; x++) {
        uint16_t c = 0;
        if (grid_mode & GRID_SMITH)
          c = smith_grid(x+x0off, y+y0);
        else if (grid_mode & GRID_ADMIT)
          c = smith_grid3(x+x0off, y+y0);
        //c = smith_grid2(x+x0, y+y0, 0.5);
        else if (grid_mode & GRID_POLAR)
          c = polar_grid(x+x0off, y+y0);
        lcd_buffer[y * w + x] |= c;
      }
    }
  }
  PULSE;

#if 1
  if (NATIVE_PLOT) expand_grid(w, h);
  /* draw rectanglar plot */
  for (t = 0; t < TRACES_MAX; t++) {
    if (!trace[t].enabled)
      continue;
    if (trace[t].type == TRC_SMITH || trace[t].type == TRC_POLAR)
      continue;
    
    if (search_index_range_x(x0, trace_index[t], &i0, &i1)) {
      if (i0 > 0)
        i0--;
      if (i1 < sweep_points-1)
        i1++;
      for (i = i0; i < i1; i++) {
        draw_trace_segment(t, i, x0, y0, w, h);
      }
    }
  }
#endif
#if 1
  /* draw polar plot */
  for (t = 0; t < TRACES_MAX; t++) {
    if (!trace[t].enabled)
      continue;
    if (trace[t].type != TRC_SMITH && trace[t].type != TRC_POLAR)
      continue;

    for (i = 1; i < sweep_points; i++)
      draw_trace_segment(t, i-1, x0, y0, w, h);
  }
#endif

  PULSE;
  //draw marker symbols on each trace
  cell_draw_markers(m, n, w, h);
  // draw trace and marker info on the top
  cell_draw_marker_info(m, n, w, h);
  PULSE;

  if (m == 0) // refpos 总在 m=0 的 Cell
    cell_draw_refpos(m, n, w, h);

  if (NATIVE_PLOT)
    nt35510_bulk(2*(OFFSETX+x0off), 2*(OFFSETY+y0), 2*w, 2*h);
  else
    nt35510_bulk_x2(OFFSETX+x0off, OFFSETY+y0, w, h);
}

// Keep the formatted strings used by the renderer. Changes below display
// precision need no LCD traffic, but a marker value can change independently
// of its trace's pixel position.
static void prepare_marker_legend(void)
{
  static int old_active = -1, old_reference = -1, old_selected = -1;
  static uint32_t old_frequency, old_reference_frequency;
  int reference = -1;
  uint32_t frequency = 0, reference_frequency = 0;
  int changed = active_marker != old_active;
  if (active_marker >= 0) {
    int index = markers[active_marker].index;
    frequency = frequencies[index];
    if (marker_delta && previous_marker >= 0 && previous_marker != active_marker &&
        markers[previous_marker].enabled) {
      reference = previous_marker;
      reference_frequency = frequencies[markers[reference].index];
    }
    for (int t = 0; t < TRACES_MAX; t++) {
      legend_line_t next = {0};
      if (trace[t].enabled) {
        trace_get_info(t, next.info, sizeof next.info);
        trace_get_value_string(t, next.value, sizeof next.value, index);
        group_readout(next.info,sizeof next.info);
        group_readout(next.value,sizeof next.value);
        next.channel = trace[t].channel;
        next.color = config.trace_color[t];
      }
      if (memcmp(&next, &legend[t], sizeof next) != 0) {
        legend[t] = next;
        changed = TRUE;
      }
    }
    changed |= old_selected != uistat.current_trace;
  }
  if (changed || reference != old_reference || frequency != old_frequency ||
      reference_frequency != old_reference_frequency) {
    markmap[current_mappage][0] = 0xffff;
    markmap[current_mappage][1] = 0xffff;
  }
  old_active = active_marker;
  old_selected = uistat.current_trace;
  old_reference = reference;
  old_frequency = frequency;
  old_reference_frequency = reference_frequency;
}

void
draw_all_cells(void)
{
  static int was_antenna;
  if(lcr_open() || version_open() || cal_handle_frame())return;
  if (antenna_active()) {
    if (!was_antenna) antenna_invalidate();
    was_antenna=1;
    antenna_draw();
    return;
  }
  if (was_antenna) { was_antenna=0; redraw_frame(); force_set_markmap(); }
  int m, n;
  prepare_marker_legend();
  for (m = 0; m < (area_width+CELLWIDTH-1) / CELLWIDTH; m++)  // 0-9 -> 0-10
    for (n = 0; n < (area_height+CELLHEIGHT-1) / CELLHEIGHT; n++) {  // 0-8
      if (is_mapmarked(m, n)) // 只绘制标记的CELL
        draw_cell(m, n);
      //ui_process();
      //if (operation_requested)
      //  return;
    }

  // keep current map for update
  swap_markmap();
  // clear map for next plotting
  clear_markmap();
}

void
redraw_marker(int marker, int update_info)
{
  if (antenna_active()) { antenna_draw(); return; }
  // mark map on new position of marker
  markmap_marker(marker);

  // mark cells on marker info
  if (update_info) {
      markmap[current_mappage][0] = 0xffff;
      #if (USE_ILI_LCD == 0)
      markmap[current_mappage][1] = 0xffff;
      #endif
  }

  draw_all_cells();
}

void
request_to_draw_cells_behind_menu(void)
{
#if USE_ILI_LCD
  int n, m;
  for (m = 7; m <= 9; m++)
    for (n = 0; n < 8; n++)
      mark_map(m, n);
  redraw_requested = TRUE;
#else
  int n, m;
  for (m = (LCD_WIDTH-60-OFFSETX+CELLOFFSETX)/CELLWIDTH; m*CELLWIDTH < LCD_WIDTH-OFFSETX+CELLOFFSETX; m++)
    for (n = 0; n < 8; n++)
      mark_map(m, n);
  redraw_requested = TRUE;
#endif
}

void
request_to_draw_cells_behind_numeric_input(void)
{
#if USE_ILI_LCD
  int n, m;
  for (m = 0; m <= 9; m++)
    for (n = 6; n < 8; n++)
      mark_map(m, n);
  redraw_requested = TRUE;
#else
  int n, m;
  for (m = 0; m*CELLWIDTH < LCD_WIDTH-OFFSETX+CELLOFFSETX; m++)
    for (n = 6; n < 8; n++)
      mark_map(m, n);
  redraw_requested = TRUE;
#endif
}

/*
=======================================
    w  CELL 的宽度
    h  CELL 的高度
    ch 某个字符
=======================================
*/
void cell_drawchar_5x7(int w, int h, uint8_t ch, int x, int y, uint16_t fg, int invert)
{
  uint16_t bits;
  int c, r;
  if (y <= -7 || y >= h || x <= -5 || x >= w)
    return;
  for(c = 0; c < 7; c++) {
    if ((y + c) < 0 || (y + c) >= h)
      continue;
    bits = x5x7_bits[(ch * 7) + c] << 8;
    if (invert)
      bits = ~bits;
    for (r = 0; r < 5; r++) {
      if ((x+r) >= 0 && (x+r) < w && (0x8000 & bits)) 
        overlay_pixel(w, x+r, y+c, fg);
      bits <<= 1;
    }
  }
}

void
cell_drawstring_5x7(int w, int h, char *str, int x, int y, uint16_t fg)
{
  while (*str) {
    cell_drawchar_5x7(w, h, *str, x, y, fg, FALSE);
    x += 5;
    str++;
  }
}

void
cell_drawstring_invert_5x7(int w, int h, char *str, int x, int y, uint16_t fg, int invert)
{
  while (*str) {
    cell_drawchar_5x7(w, h, *str, x, y, fg, invert);
    x += 5;
    str++;
  }
}

/*
=======================================
    w  CELL 的宽度
    h  CELL 的高度
    ch 某个字符
=======================================
*/
void cell_drawchar_06x13(int w, int h, uint8_t ch, int x, int y, uint16_t fg, int invert)
{
  uint16_t bits;
  int c, r;
  if (y <= -13 || y >= h || x <= -6 || x >= w)
    return;
  for(c = 0; c < 13; c++) {
    if ((y + c) < 0 || (y + c) >= h)
      continue;
    bits = font_row(&font_06x13,ch,c);
    if (invert)
      bits = ~bits;
    for (r = 0; r < 6; r++) {
      if ((x+r) >= 0 && (x+r) < w && (0x8000 & bits)) 
        overlay_pixel(w, x+r, y+c, fg);
      bits <<= 1;
    }
  }
}

void
cell_drawstring_06x13(int w, int h, char *str, int x, int y, uint16_t fg)
{
  while (*str) {
    cell_drawchar_06x13(w, h, *str, x, y, fg, FALSE);
    x += 6;
    str++;
  }
}

void
cell_drawstring_invert_06x13(int w, int h, char *str, int x, int y, uint16_t fg, int invert)
{
  while (*str) {
    cell_drawchar_06x13(w, h, *str, x, y, fg, invert);
    x += 6;
    str++;
  }
}

/*
=======================================
    显示 mark 点的信息
=======================================
*/
void cell_draw_marker_info(int m, int n, int w, int h)
{
    char buf[24];
    int t;

    if (n < 0 || n > 1)
        return;
    if (active_marker < 0)
        return;

    int idx = markers[active_marker].index;
    int j = 0;
    for (t = 0; t < TRACES_MAX; t++) {
        if (!trace[t].enabled)
            continue;
        int xpos = 1 + (j%2)*P_CENTER_X;
        #if USE_ILI_LCD
        int ypos = 1 + (j/2)*7;
        #else
        int ypos = 1 + (j/2)*13;
        #endif
        xpos -= m * CELLWIDTH -CELLOFFSETX;
        ypos -= n * CELLHEIGHT;
        if (trace[t].channel == 0) {
            chsnprintf(buf, sizeof buf, "S11");
        } else {
            chsnprintf(buf, sizeof buf, "S21");
        }
        if (n == 0)
        {
            #if USE_ILI_LCD
            cell_drawstring_invert_5x7(w, h, buf, xpos, ypos, config.trace_color[t], t == uistat.current_trace);
            xpos += 20;
            cell_drawstring_5x7(w, h, legend[t].info, xpos, ypos, config.trace_color[t]);
            xpos += 64;
            cell_drawstring_5x7(w, h, legend[t].value, xpos, ypos, config.trace_color[t]);
            #else
            cell_drawstring_invert_06x13(w, h, buf, xpos, ypos, config.trace_color[t], t == uistat.current_trace);
            xpos += 22;
            cell_drawstring_06x13(w, h, legend[t].info, xpos, ypos, config.trace_color[t]);
            xpos += 77;
            cell_drawstring_06x13(w, h, legend[t].value, xpos, ypos, config.trace_color[t]);
            #endif
        }
        j++;
    }

    // draw marker frequency
    #if USE_ILI_LCD
    int xpos = 192;
    int ypos = 1 + (j/2)*7;
    xpos -= m * CELLWIDTH -CELLOFFSETX;
    ypos -= n * CELLHEIGHT;
    chsnprintf(buf, sizeof buf, "%d:", active_marker + 1);
    cell_drawstring_5x7(w, h, buf, xpos, ypos, 0xffff);
    xpos += 16;
    frequency_string(buf, sizeof buf, frequencies[idx]);
    cell_drawstring_5x7(w, h, buf, xpos, ypos, 0xffff);

    // draw marker delta
    if (marker_delta && previous_marker >= 0 && active_marker != previous_marker &&
        markers[previous_marker].enabled) {
        int idx0 = markers[previous_marker].index;
        xpos = 192;
        xpos -= m * CELLWIDTH -CELLOFFSETX;
        ypos += 7;
        chsnprintf(buf, sizeof buf, "\001%d:", previous_marker+1);
        cell_drawstring_5x7(w, h, buf, xpos, ypos, 0xffff);
        xpos += 16;
        frequency_string(buf, sizeof buf, frequencies[idx] - frequencies[idx0]);
        cell_drawstring_5x7(w, h, buf, xpos, ypos, 0xffff);
    }
    #else
    int xpos = 192+30;
    int ypos = 1 + (j/2)*13;
    xpos -= m * CELLWIDTH -CELLOFFSETX;
    ypos -= n * CELLHEIGHT;
    chsnprintf(buf, sizeof buf, "%d:", active_marker + 1);
    cell_drawstring_06x13(w, h, buf, xpos, ypos, 0xffff);
    xpos += 19;
    frequency_string(buf, sizeof buf, frequencies[idx]);
    cell_drawstring_06x13(w, h, buf, xpos, ypos, 0xffff);

    // draw marker delta
    if (marker_delta && previous_marker >= 0 && active_marker != previous_marker &&
        markers[previous_marker].enabled) {
        int idx0 = markers[previous_marker].index;
        xpos = 192+30;
        xpos -= m * CELLWIDTH -CELLOFFSETX;
        ypos += 13;
        chsnprintf(buf, sizeof buf, "\001%d:", previous_marker+1);
        cell_drawstring_06x13(w, h, buf, xpos, ypos, 0xffff);
        xpos += 19;
        frequency_string(buf, sizeof buf, frequencies[idx] - frequencies[idx0]);
        cell_drawstring_06x13(w, h, buf, xpos, ypos, 0xffff);
    }
    /*
    int xpos = 192+30;
    int ypos = 1 + (j/2)*13;
    xpos -= m * CELLWIDTH -CELLOFFSETX;
    ypos -= n * CELLHEIGHT;
    chsnprintf(buf, sizeof buf, "%d:", active_marker + 1);
    cell_drawstring_5x7(w, h, buf, xpos, ypos, 0xffff);
    xpos += 16;
    frequency_string(buf, sizeof buf, frequencies[idx]);
    cell_drawstring_5x7(w, h, buf, xpos, ypos, 0xffff);

    // draw marker delta
    if (marker_delta && previous_marker >= 0 && active_marker != previous_marker &&
        markers[previous_marker].enabled) {
        int idx0 = markers[previous_marker].index;
        xpos = 192+30;
        xpos -= m * CELLWIDTH -CELLOFFSETX;
        ypos += 7;
        chsnprintf(buf, sizeof buf, "\001%d:", previous_marker+1);
        cell_drawstring_5x7(w, h, buf, xpos, ypos, 0xffff);
        xpos += 16;
        frequency_string(buf, sizeof buf, frequencies[idx] - frequencies[idx0]);
        cell_drawstring_5x7(w, h, buf, xpos, ypos, 0xffff);
    }*/
    #endif
}

/* Insert display-only digit groups without truncating the numeric value. */
void group_readout(char *text,size_t capacity)
{
  size_t length=strlen(text);
  for(size_t i=0;i<length;){
    if(text[i]<'0' || text[i]>'9'){i++;continue;}
    size_t start=i;
    while(text[i]>='0' && text[i]<='9')i++;
    size_t digits=i-start, gaps=(digits-1)/3;
    if(!gaps || length+gaps>=capacity)continue;
    size_t first=(start && text[start-1]=='.') ? 3 : (digits-1)%3+1;
    for(size_t pos=start+first;pos<i;pos+=4){
      memmove(text+pos+1,text+pos,length-pos+1);
      text[pos]=' ';
      length++;
      i++;
    }
  }
}

void
frequency_string(char *buf, size_t len, int32_t freq)
{
  if (freq < 0) {
    freq = -freq;
    *buf++ = '-';
    len -= 1;
  }
  if (freq < 1000) {
    chsnprintf(buf, len, "%d Hz", (int)freq);
  } else if (freq < 1000000) {
    chsnprintf(buf, len, "%d.%03d kHz",
             (int)(freq / 1000),
             (int)(freq % 1000));
  } else {
    chsnprintf(buf, len, "%d.%03d%03d MHz",
             (int)(freq / 1000000),
             (int)((freq / 1000) % 1000),
             (int)(freq % 1000));
  }
  group_readout(buf,len);
}

void
draw_frequencies(void)
{
  if (antenna_active()) return;
  char buf[40];
  if (frequency1 > 0) {
    int start = frequency0;
    int stop = frequency1;
    strcpy(buf, "START ");
    frequency_string(buf+6, 24-6, start);
    strcat(buf, "    ");
    #if USE_ILI_LCD
    nt35510_drawstring_5x7_x2(buf, OFFSETX, HEIGHT, 0xffff, 0x0000);
    #else
    nt35510_drawstring_5x7(buf, OFFSETX, HEIGHT, 0xffff, 0x0000);
    #endif
    strcpy(buf, "STOP ");
    frequency_string(buf+5, 24-5, stop);
    strcat(buf, "    ");
    #if USE_ILI_LCD
    nt35510_drawstring_5x7_x2(buf, 205, HEIGHT, 0xffff, 0x0000);
    #else
    nt35510_drawstring_5x7(buf, 270, HEIGHT, 0xffff, 0x0000);
    #endif
  } else if (frequency1 < 0) {
    int fcenter = frequency0;
    int fspan = -frequency1;
    strcpy(buf, "CENTER ");
    frequency_string(buf+7, 24-7, fcenter);
    strcat(buf, "    ");
    #if USE_ILI_LCD
    nt35510_drawstring_5x7_x2(buf, OFFSETX, HEIGHT, 0xffff, 0x0000);
    #else
    nt35510_drawstring_5x7(buf, OFFSETX, HEIGHT, 0xffff, 0x0000);
    #endif
    strcpy(buf, "SPAN ");
    frequency_string(buf+5, 24-5, fspan);
    strcat(buf, "    ");
    #if USE_ILI_LCD
    nt35510_drawstring_5x7_x2(buf, 205, HEIGHT, 0xffff, 0x0000);
    #else
    nt35510_drawstring_5x7(buf, 270, HEIGHT, 0xffff, 0x0000);
    #endif
  } else {
    int fcenter = frequency0;
    chsnprintf(buf,sizeof buf,"CW %d.%03d%03d MHz    ",fcenter/1000000,
               (fcenter/1000)%1000,fcenter%1000);
    group_readout(buf,sizeof buf);
    nt35510_drawstring_5x7(buf, OFFSETX, HEIGHT, 0xffff, 0x0000);
    chsnprintf(buf, 24, "                             ");
    #if USE_ILI_LCD
    nt35510_drawstring_5x7_x2(buf, 205, HEIGHT, 0xffff, 0x0000);
    #else
    nt35510_drawstring_5x7(buf, 270, HEIGHT, 0xffff, 0x0000);
    #endif
  }
#if !USE_ILI_LCD
  draw_cal_status();
  draw_battery_voltage(vbat);
#endif
}

void
draw_cal_status(void)
{
  if (antenna_active() || cal_guide_open()) return;
#if USE_ILI_LCD
  int x = 0;
  int y = 100;
#define YSTEP 7
  nt35510_fill_x2(0, y, 10, 6*YSTEP, 0x0000);
  if (cal_status & CALSTAT_APPLY) {
    char c[3] = "C0";
    if (cal_status & CALSTAT_INTERPOLATED)
      c[0] = 'c';
    if (active_props == &current_props)
      c[1] = '*';
    else
      c[1] += lastsaveid;
    nt35510_drawstring_5x7_x2(c, x, y, 0xffff, 0x0000);
    y += YSTEP;
  }

  if (cal_status & CALSTAT_ED) {
    nt35510_drawstring_5x7_x2("D", x, y, 0xffff, 0x0000);
    y += YSTEP;
  }
  if (cal_status & CALSTAT_ER) {
    nt35510_drawstring_5x7_x2("R", x, y, 0xffff, 0x0000);
    y += YSTEP;
  }
  if (cal_status & CALSTAT_ES) {
    nt35510_drawstring_5x7_x2("S", x, y, 0xffff, 0x0000);
    y += YSTEP;
  }
  if (cal_status & CALSTAT_ET) {
    nt35510_drawstring_5x7_x2("T", x, y, 0xffff, 0x0000);
    y += YSTEP;
  }
  if (cal_status & CALSTAT_EX) {
    nt35510_drawstring_5x7_x2("X", x, y, 0xffff, 0x0000);
    y += YSTEP;
  }
#else
  if (area_height < HEIGHT) return;
  char status[9];
  unsigned n = 0;
  if (cal_status & CALSTAT_APPLY) {
    status[n++] = (cal_status & CALSTAT_INTERPOLATED) ? 'c' : 'C';
    status[n++] = active_props == &current_props ? '*' : '0' + lastsaveid;
    status[n++] = ' ';
  }
  if (cal_status & CALSTAT_ED) status[n++] = 'D';
  if (cal_status & CALSTAT_ER) status[n++] = 'R';
  if (cal_status & CALSTAT_ES) status[n++] = 'S';
  if (cal_status & CALSTAT_ET) status[n++] = 'T';
  if (cal_status & CALSTAT_EX) status[n++] = 'X';
  if (n < sizeof(status)-1)
    nt35510_fill(2*138 + 10*n, 2*HEIGHT, 10*(sizeof(status)-1-n), 14, 0);
  status[n] = 0;
  nt35510_drawstring_5x7(status, 138, HEIGHT, 0xffff, 0);
#endif
}

void
draw_battery_status()
{
    int w = 10, h = 14;
    int x = 0, y = 0;
    int i, c;
    uint16_t *buf = lcd_buffer;
    uint8_t vbati = vbat2bati(vbat);
    uint16_t col = vbati == 0 ? BRG556(0, 255, 0) : BRG556(0, 0, 240);
    memset(lcd_buffer, 0, w * h * 2);

    // battery head
    x = 3;
    buf[y * w + x++] = col;
    buf[y * w + x++] = col;
    buf[y * w + x++] = col;
    buf[y * w + x++] = col;

    y++;
    x = 3;
    buf[y * w + x++] = col;
    x++; x++;
    buf[y * w + x++] = col;

    y++;
    x = 1;
    for (i = 0; i < 8; i++)
        buf[y * w + x++] = col;

    for (c = 0; c < 3; c++) {
        y++;
        x = 1;
        buf[y * w + x++] = col;
        x++; x++; x++; x++; x++; x++;
        buf[y * w + x++] = col;

        y++;
        x = 1;
        buf[y * w + x++] = col;
        x++;
        for (i = 0; i < 4; i++)
            buf[y * w + x++] = ( ((c+1) * 25) >= (100 - vbati)) ? col : 0;
        x++;
        buf[y * w + x++] = col;

        y++;
        x = 1;
        buf[y * w + x++] = col;
        x++;
        for (i = 0; i < 4; i++)
            buf[y * w + x++] = ( ((c+1) * 25) >= (100 - vbati)) ? col : 0;
        x++;
        buf[y * w + x++] = col;
    }

    // battery foot
    y++;
    x = 1;
    buf[y * w + x++] = col;
    x++; x++; x++; x++; x++; x++;
    buf[y * w + x++] = col;

    y++;
    x = 1;
    for (i = 0; i < 8; i++)
        buf[y * w + x++] = col;

    nt35510_bulk_x2(0, 1, w, h);
}

void
request_to_redraw_grid(void)
{
  force_set_markmap();
  redraw_requested = TRUE;
}

void
redraw_frame(void)
{
  antenna_invalidate();
  if(antenna_active())return; /* The native renderer already replaces the full frame. */
  nt35510_fill_x2(0, 0, LCD_WIDTH, LCD_HEIGHT, 0);
  draw_frequencies();
  draw_cal_status();
}

/*void
redraw_all(void)
{
  redraw();
  force_set_markmap();
  draw_all_cells();
  }*/

void
plot_init(void)
{
  force_set_markmap();
}

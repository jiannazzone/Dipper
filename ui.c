/*
 * Copyright (c) 2019-2023, Dmitry (DiSlord) dislordlive@gmail.com
 * Based on TAKAHASHI Tomohiro (TTRFTECH) edy555@gmail.com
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

/*
 * Dipper input layer: jog switch, resistive touch panel, touch calibration,
 * DFU entry, and a portrait test screen drawn with dt_gfx. NanoVNA-D's
 * landscape menus, keypads and file browser have been removed; the portrait
 * UI (doc/ui-plan.md) replaces the test screen.
 */

#include "nanovna.h"
#include "hal.h"
#include "dt_gfx.h"
#include <string.h>

// Screen orientation. dt_gfx screens are portrait with the ports on top
// (rotation 1, MADCTL MY on the ILI9341); 'config flip 1' turns them over.
// Touch calibration, the touch test and the DFU message still draw landscape
// with lcd.c's own text.
#define UI_ROT_PORTRAIT       1
#define UI_ROT_PORTRAIT_FLIP  3

static void ui_set_portrait(void) {
  lcd_bulk_finish();
  lcd_set_rotation(VNA_MODE(VNA_MODE_FLIP_DISPLAY) ? UI_ROT_PORTRAIT_FLIP : UI_ROT_PORTRAIT);
}

static void ui_set_landscape(void) {
  lcd_set_flip(VNA_MODE(VNA_MODE_FLIP_DISPLAY));
}

// Use size optimization (UI not need fast speed, better have smallest size)
#pragma GCC optimize ("Os")

#define BUTTON_DOWN_LONG_TICKS      MS2ST(500)   // 500ms
#define BUTTON_DOUBLE_TICKS         MS2ST(250)   // 250ms
#define BUTTON_REPEAT_TICKS         MS2ST( 30)   //  30ms
#define BUTTON_DEBOUNCE_TICKS       MS2ST( 20)   //  20ms

/* lever switch assignment */
#define BUTTON_DOWN                 (1<<GPIOA_LEVER1)
#define BUTTON_PUSH                 (1<<GPIOA_PUSH)
#define BUTTON_UP                   (1<<GPIOA_LEVER2)
#define READ_BUTTONS()              (palReadPort(GPIOA) & (BUTTON_DOWN | BUTTON_PUSH | BUTTON_UP))

static uint16_t  last_button = 0b0000;
static systime_t last_button_down_ticks;
static systime_t last_button_repeat_ticks;

#define TOUCH_INTERRUPT_ENABLED     1
static uint8_t touch_status_flag = 0;
static uint8_t last_touch_status = EVT_TOUCH_NONE;
static int16_t last_touch_x;
static int16_t last_touch_y;
uint8_t operation_requested = OP_NONE;

// Redraw request flags (see REDRAW_ in nanovna.h)
uint16_t redraw_request = REDRAW_ALL;

// Touch calibration mark
#define CALIBRATION_OFFSET 16
#define TOUCH_MARK_W        9
#define TOUCH_MARK_H        9
#define TOUCH_MARK_X        4
#define TOUCH_MARK_Y        4
static const uint8_t touch_bitmap[]={
  _BMP16(0b0000100000000000),
  _BMP16(0b0100100100000000),
  _BMP16(0b0010101000000000),
  _BMP16(0b0000100000000000),
  _BMP16(0b1111011110000000),
  _BMP16(0b0000100000000000),
  _BMP16(0b0010101000000000),
  _BMP16(0b0100100100000000),
  _BMP16(0b0000100000000000),
};

//*******************************************************************************
// Jog switch
//*******************************************************************************
static uint16_t get_buttons(void) {
  uint16_t cur_button = READ_BUTTONS();
#ifdef __FLIP_DISPLAY__
  // swap bits in byte (swap leveler left and right bits for rotated display)
  if (VNA_MODE(VNA_MODE_FLIP_DISPLAY) && (((cur_button>>GPIOA_LEVER1)^(cur_button>>GPIOA_LEVER2))&1)) cur_button^= (1<<GPIOA_LEVER1)|(1<<GPIOA_LEVER2);
#endif
  return cur_button;
}

uint16_t ui_button_check(void) {
  systime_t ticks;
  // Debounce input
  while(TRUE) {
    ticks = chVTGetSystemTimeX();
    if(ticks - last_button_down_ticks > BUTTON_DEBOUNCE_TICKS)
      break;
    chThdSleepMilliseconds(2);
  }
  uint16_t status = 0;
  uint16_t cur_button = get_buttons();
  // Detect only changed and pressed buttons
  uint16_t button_set = (last_button ^ cur_button) & cur_button;
  last_button_down_ticks = ticks;
  last_button = cur_button;

  if (button_set & BUTTON_PUSH)
    status |= EVT_BUTTON_SINGLE_CLICK;
  if (button_set & BUTTON_UP)
    status |= EVT_UP;
  if (button_set & BUTTON_DOWN)
    status |= EVT_DOWN;
  return status;
}

uint16_t ui_button_wait_release(void) {
  while (TRUE) {
    systime_t ticks = chVTGetSystemTimeX();
    systime_t dt = ticks - last_button_down_ticks;
    chThdSleepMilliseconds(10);
    uint16_t cur_button = get_buttons();
    uint16_t changed = last_button ^ cur_button;
    if (dt >= BUTTON_DOWN_LONG_TICKS && (cur_button & BUTTON_PUSH))
      return EVT_BUTTON_DOWN_LONG;
    if (changed & BUTTON_PUSH) // release
      return EVT_BUTTON_SINGLE_CLICK;

    if (changed) {
      // finished
      last_button = cur_button;
      last_button_down_ticks = ticks;
      return 0;
    }

    if (dt > BUTTON_DOWN_LONG_TICKS &&
        ticks > last_button_repeat_ticks) {
      uint16_t status = 0;
      if (cur_button & BUTTON_DOWN)
        status |= EVT_DOWN | EVT_REPEAT;
      if (cur_button & BUTTON_UP)
        status |= EVT_UP | EVT_REPEAT;
      last_button_repeat_ticks = ticks + BUTTON_REPEAT_TICKS;
      return status;
    }
  }
}

//*******************************************************************************
// Software Touch module
//*******************************************************************************
static int touch_measure_y(void) {
  // drive low to high on X line (coordinates from top to bottom)
  palClearPad(GPIOB, GPIOB_XN);
  // open Y line (At this state after touch_prepare_sense)
  palSetPadMode(GPIOA, GPIOA_YP, PAL_MODE_INPUT_ANALOG);   // <- ADC_TOUCH_Y channel
  return adc_single_read(ADC_TOUCH_Y);
}

static int touch_measure_x(void) {
  // drive high to low on Y line (coordinates from left to right)
  palSetPad(GPIOB, GPIOB_YN);
  palClearPad(GPIOA, GPIOA_YP);
  // Set Y line as output
  palSetPadMode(GPIOB, GPIOB_YN, PAL_MODE_OUTPUT_PUSHPULL);
  palSetPadMode(GPIOA, GPIOA_YP, PAL_MODE_OUTPUT_PUSHPULL);
  // Set X line as input
  palSetPadMode(GPIOB, GPIOB_XN, PAL_MODE_INPUT);        // Hi-z mode
  palSetPadMode(GPIOA, GPIOA_XP, PAL_MODE_INPUT_ANALOG); // <- ADC_TOUCH_X channel
  return adc_single_read(ADC_TOUCH_X);
}

// Manually measure touch event
static inline int
touch_status(void)
{
  return adc_single_read(ADC_TOUCH_Y) > TOUCH_THRESHOLD;
}

static void touch_prepare_sense(void) {
  // Set Y line as input
  palSetPadMode(GPIOB, GPIOB_YN, PAL_MODE_INPUT);          // Hi-z mode
  palSetPadMode(GPIOA, GPIOA_YP, PAL_MODE_INPUT_PULLDOWN); // Use pull
  // drive high on X line (for touch sense on Y)
  palSetPad(GPIOB, GPIOB_XN);
  palSetPad(GPIOA, GPIOA_XP);
  // force high X line
  palSetPadMode(GPIOB, GPIOB_XN, PAL_MODE_OUTPUT_PUSHPULL);
  palSetPadMode(GPIOA, GPIOA_XP, PAL_MODE_OUTPUT_PUSHPULL);
}

static void touch_start_watchdog(void) {
  if (touch_status_flag&TOUCH_INTERRUPT_ENABLED) return;
  touch_status_flag^=TOUCH_INTERRUPT_ENABLED;
  adc_start_analog_watchdog();
}

static void touch_stop_watchdog(void) {
  if (!(touch_status_flag&TOUCH_INTERRUPT_ENABLED)) return;
  touch_status_flag^=TOUCH_INTERRUPT_ENABLED;
  adc_stop_analog_watchdog();
}

// Touch panel timer check (check press frequency 20Hz)
#if HAL_USE_GPT == TRUE
static const GPTConfig gpt3cfg = {
  1000,   // 1kHz timer clock.
  NULL,   // Timer callback.
  0x0020, // CR2:MMS=02 to output TRGO
  0
};

static void init_Timers(void) {
  gptStart(&GPTD3, &gpt3cfg);         // Init timer 3
  gptStartContinuous(&GPTD3, 10);     // Start timer 10ms period (use 1kHz clock)
}
#else
static void init_Timers(void) {
  initTimers();
  startTimer(TIM3, 10);               // Start timer 10ms period (use 1kHz clock)
}
#endif

//
// Touch init function init timer 3 trigger adc for check touch interrupt, and run measure
//
static void touch_init(void) {
  // Prepare pin for measure touch event
  touch_prepare_sense();
  // Start touch interrupt, used timer_3 ADC check threshold:
  init_Timers();
  touch_start_watchdog();             // Start ADC watchdog (measure by timer 3 interval and trigger interrupt if touch pressed)
}

// Main software touch function, should:
// set last_touch_x and last_touch_x
// return touch status
int ui_touch_check(void) {
  touch_stop_watchdog();

  int stat = touch_status();
  if (stat) {
    int y = touch_measure_y();
    int x = touch_measure_x();
    touch_prepare_sense();
    if (touch_status())
    {
      last_touch_x = x;
      last_touch_y = y;
    }
  }

  if (stat != last_touch_status) {
    last_touch_status = stat;
    return stat ? EVT_TOUCH_PRESSED : EVT_TOUCH_RELEASED;
  }
  return stat ? EVT_TOUCH_DOWN : EVT_TOUCH_NONE;
}

static inline void touch_wait_release(void) {
  while (ui_touch_check() != EVT_TOUCH_RELEASED)
    chThdSleepMilliseconds(10);
}

static void getTouchPoint(uint16_t x, uint16_t y, const char *name, int16_t *data) {
  // Clear screen and ask for press
  lcd_set_colors(LCD_FG_COLOR, LCD_BG_COLOR);
  lcd_clear_screen();
  lcd_blitBitmap(x, y, TOUCH_MARK_W, TOUCH_MARK_H, (const uint8_t*)touch_bitmap);
  lcd_printf((LCD_WIDTH-FONT_STR_WIDTH(18))/2, (LCD_HEIGHT-FONT_GET_HEIGHT)/2, "TOUCH %s *", name);
  // Wait release, and fill data
  touch_wait_release();
  data[0] = last_touch_x;
  data[1] = last_touch_y;
}

void ui_touch_cal_exec(void) {
  ui_set_landscape();
  const uint16_t x1 = CALIBRATION_OFFSET - TOUCH_MARK_X;
  const uint16_t y1 = CALIBRATION_OFFSET - TOUCH_MARK_Y;
  const uint16_t x2 = LCD_WIDTH  - 1 - CALIBRATION_OFFSET - TOUCH_MARK_X;
  const uint16_t y2 = LCD_HEIGHT - 1 - CALIBRATION_OFFSET - TOUCH_MARK_Y;
  uint16_t p1 = 0, p2 = 2;
#ifdef __FLIP_DISPLAY__
  if (VNA_MODE(VNA_MODE_FLIP_DISPLAY)) {p1 = 2, p2 = 0;}
#endif
  getTouchPoint(x1, y1, "UPPER LEFT", &config._touch_cal[p1]);
  getTouchPoint(x2, y2, "LOWER RIGHT", &config._touch_cal[p2]);
  request_to_redraw(REDRAW_ALL);
}

void ui_touch_position(int *x, int *y) {
  int tx, ty;
  tx = (LCD_WIDTH - 1 - 2 * CALIBRATION_OFFSET)*(last_touch_x - config._touch_cal[0]) / (config._touch_cal[2] - config._touch_cal[0]) + CALIBRATION_OFFSET;
  if (tx<0) tx = 0; else if (tx>=LCD_WIDTH ) tx = LCD_WIDTH -1;
  ty = (LCD_HEIGHT- 1 - 2 * CALIBRATION_OFFSET)*(last_touch_y - config._touch_cal[1]) / (config._touch_cal[3] - config._touch_cal[1]) + CALIBRATION_OFFSET;
  if (ty<0) ty = 0; else if (ty>=LCD_HEIGHT) ty = LCD_HEIGHT-1;
#ifdef __FLIP_DISPLAY__
  if (VNA_MODE(VNA_MODE_FLIP_DISPLAY)) {
    tx = LCD_WIDTH - 1 - tx;
    ty = LCD_HEIGHT - 1 - ty;
  }
#endif
  *x = tx;
  *y = ty;
}

// Portrait (ports on top) from the landscape position: the LCD turned a
// quarter turn (rotation 1). ui_touch_position() already mirrors it for
// 'config flip 1', which turns the portrait screen over (rotation 3).
void ui_touch_portrait(int *x, int *y) {
  int lx, ly;
  ui_touch_position(&lx, &ly);
  *x = LCD_HEIGHT - 1 - ly;
  *y = lx;
}

void ui_touch_draw_test(void) {
  int x0, y0;
  int x1, y1;
  ui_set_landscape();
  lcd_set_colors(LCD_FG_COLOR, LCD_BG_COLOR);
  lcd_clear_screen();
  lcd_drawstring(10, LCD_HEIGHT - FONT_GET_HEIGHT, "TOUCH TEST: DRAG PANEL, PRESS BUTTON TO FINISH");

  while (1) {
    if (ui_button_check() & EVT_BUTTON_SINGLE_CLICK) break;
    if (ui_touch_check() == EVT_TOUCH_PRESSED) {
      ui_touch_position(&x0, &y0);
      do {
        lcd_printf(10, 30, "%3d %3d ", x0, y0);
        chThdSleepMilliseconds(50);
        ui_touch_position(&x1, &y1);
        lcd_line(x0, y0, x1, y1);
        x0 = x1;
        y0 = y1;
      } while (ui_touch_check() != EVT_TOUCH_RELEASED);
    }
  }
  request_to_redraw(REDRAW_ALL);
}

#ifdef __DFU_SOFTWARE_MODE__
void ui_enter_dfu(void) {
  touch_stop_watchdog();
  ui_set_landscape();
  int x = 5, y = 20;
  lcd_set_colors(LCD_FG_COLOR, LCD_BG_COLOR);
  // leave a last message
  lcd_clear_screen();
  lcd_drawstring(x, y, "DFU: Device Firmware Update Mode\n"
                       "To exit DFU mode, please reset device yourself.");
  boardDFUEnter();
}
#endif

//*******************************************************************************
// config._vna_mode flags
//*******************************************************************************
void apply_VNA_mode(uint16_t idx, vna_mode_ops operation) {
  uint32_t m = 1<<idx;
  uint32_t old = config._vna_mode;
       if (operation == VNA_MODE_CLR) config._vna_mode&=~m; // clear
  else if (operation == VNA_MODE_SET) config._vna_mode|= m; // set
  else                                config._vna_mode^= m; // toggle
  if (old == config._vna_mode) return;
  request_to_redraw(REDRAW_BACKUP);
  // Custom processing after apply
  switch(idx) {
#ifdef __FLIP_DISPLAY__
    case VNA_MODE_FLIP_DISPLAY:
      lcd_set_flip(VNA_MODE(VNA_MODE_FLIP_DISPLAY));
      request_to_redraw(REDRAW_ALL);
    break;
#endif
  }
}

//*******************************************************************************
// Test screen, drawn with dt_gfx (replaced by the main SWR screen, #13)
//*******************************************************************************
// Dark theme colours (doc/ui-plan.md)
#define C_BG      DT_RGB(0x0B, 0x0E, 0x12)
#define C_FG      DT_RGB(0xF4, 0xF6, 0xF8)
#define C_DIM     DT_RGB(0x9A, 0xA4, 0xAF)
#define C_PANEL   DT_RGB(0x15, 0x1B, 0x22)
#define C_ACCENT  DT_RGB(0x46, 0xC8, 0xE8)
#define C_GOOD    DT_RGB(0x5B, 0xE3, 0x9A)
#define C_OK      DT_RGB(0xFF, 0xC8, 0x5C)
#define C_HIGH    DT_RGB(0xFF, 0x8A, 0x7A)
#define C_GRID    DT_RGB(0x33, 0x40, 0x4D)

// spi_buffer holds the strip being sent (its first rows) and the display list
// (the rest). FatFs also keeps its buffers there, but only between frames.
// One row at a time, as on DipStick-H: the display list then costs no RAM.
#define UI_STRIP_ROWS 1
_Static_assert((SPI_BUFFER_SIZE - UI_STRIP_ROWS * DT_LCD_W) * sizeof(pixel_t) >= DT_GFX_MIN_MEMORY + 256,
               "spi_buffer has no room for the display list");

static bool ui_have_sweep;      // measured[] holds a finished sweep
static int  ui_dip;             // lowest SWR point of the last frame
static int  ui_marker = -1;     // marker point, -1: follow the dip
static char ui_last_input[32] = "Last input: none";

// Test screen chart, in portrait pixels
#define UI_CHART_X   8
#define UI_CHART_Y 166
#define UI_CHART_W 224
#define UI_CHART_H 110

static void ui_flush(int y, int h, const uint16_t *buf) {
  (void)buf;                    // buf is spi_buffer, which lcd_bulk() sends
  lcd_bulk(0, y, DT_LCD_W, h);
}

static float ui_swr(int i) {
  float re = measured[0][i][0], im = measured[0][i][1];
  float g = vna_sqrtf(re * re + im * im);
  if (g >= 0.999f) return 999.0f;
  return (1.0f + g) / (1.0f - g);
}

static int ui_chart_y(float swr, int top, int h) {   // SWR 1 at the bottom, 4 and over at the top
  if (swr > 4.0f) swr = 4.0f;
  return top + (int)((1.0f - (swr - 1.0f) / 3.0f) * (h - 1) + 0.5f);
}

static void ui_draw_test_screen(void) {
  char s[40];
  dt_gfx_set_memory(&spi_buffer[UI_STRIP_ROWS * DT_LCD_W], (SPI_BUFFER_SIZE - UI_STRIP_ROWS * DT_LCD_W) * sizeof(pixel_t));
  dt_gfx_begin(C_BG);

  // Status bar
  dt_rect(0, 0, DT_W, 24, C_PANEL);
  dt_text(8, 2, &dt_font_head, C_ACCENT, DT_LEFT, "Dipper");
  dt_text(DT_W - 8, 5, &dt_font_small, C_DIM, DT_RIGHT, DIPPER_VERSION);

  // SWR at the dip (the lowest SWR), or at the marker once it is moved
  int n = sweep_points, dip = 0;
  for (int i = 1; i < n; i++)
    if (ui_swr(i) < ui_swr(dip)) dip = i;
  ui_dip = dip;
  if (ui_marker >= n) ui_marker = n - 1;
  int mk = ui_marker < 0 ? dip : ui_marker;
  float swr = ui_swr(mk);
  dt_text(10, 32, &dt_font_small, C_DIM, DT_LEFT, ui_marker < 0 ? "SWR AT DIP" : "SWR AT MARKER");
  if (!ui_have_sweep) {
    dt_text(10, 60, &dt_font_head, C_FG, DT_LEFT, "Sweeping" DT_S_ELLIPSIS);
  } else {
    if (swr >= 10.0f) dt_text(8, 44, &dt_font_huge, C_FG, DT_LEFT, ">10");
    else { plot_printf(s, sizeof s, "%.2f", swr); dt_text(8, 44, &dt_font_huge, C_FG, DT_LEFT, dt_strdup(s)); }
    const char *word = swr <= 1.5f ? "GOOD" : swr <= 2.0f ? "OK" : swr <= 3.0f ? "HIGH" : "VERY HIGH";
    const char *note = swr <= 1.5f ? "under 1.5:1" : swr <= 2.0f ? "under 2:1" : swr <= 3.0f ? "over 2:1" : "over 3:1";
    dt_color_t qc = swr <= 1.5f ? C_GOOD : swr <= 2.0f ? C_OK : C_HIGH;
    dt_text(DT_W - 10, 58, &dt_font_head, qc, DT_RIGHT, word);
    dt_text(DT_W - 10, 78, &dt_font_small, C_DIM, DT_RIGHT, note);
    plot_printf(s, sizeof s, "at %.3f MHz", getFrequency(mk) / 1e6f);
    dt_text(10, 106, &dt_font_head, C_FG, DT_LEFT, dt_strdup(s));
  }

  // Sweep and calibration
  plot_printf(s, sizeof s, "%.3f to %.3f MHz, %d points", getFrequency(0) / 1e6f, getFrequency(n - 1) / 1e6f, n);
  dt_text(10, 130, &dt_font_small, C_DIM, DT_LEFT, dt_strdup(s));
  bool cal = cal_status & CALSTAT_APPLY;
  dt_text(10, 146, &dt_font_bold, cal ? C_GOOD : C_OK, DT_LEFT, cal ? "CAL ON" : "NO CAL");

  // SWR chart
  const int cx = UI_CHART_X, cy = UI_CHART_Y, cw = UI_CHART_W, ch = UI_CHART_H;
  dt_frame(cx, cy, cw, ch, 1, C_GRID);
  dt_hdash(cx + 1, ui_chart_y(2.0f, cy + 1, ch - 2), cw - 2, 1, 3, 3, C_GRID);
  dt_text(cx + 4, ui_chart_y(2.0f, cy + 1, ch - 2) - 12, &dt_font_tiny, C_DIM, DT_LEFT, "2:1");
  int16_t *xy = ui_have_sweep ? dt_points(n) : NULL;
  if (xy) {
    for (int i = 0; i < n; i++) {
      xy[2 * i]     = cx + 1 + i * (cw - 3) / (n - 1);
      xy[2 * i + 1] = ui_chart_y(ui_swr(i), cy + 1, ch - 2);
    }
    if (ui_marker >= 0) dt_vline(xy[2 * mk], cy + 1, ch - 2, 1, C_FG);
    dt_polyline(xy, n, 2, C_ACCENT);
    dt_circle(xy[2 * dip] * 16, xy[2 * dip + 1] * 16, 4 * 16, 2, C_FG);
  }

  // Footer: what the input layer last saw, for checking it on the H
  dt_text(DT_W / 2, 284, &dt_font_small, C_DIM, DT_CENTER, "Jog or tap the chart: marker. Hold: dip");
  dt_text(DT_W / 2, 302, &dt_font_small, C_FG, DT_CENTER, dt_strdup(ui_last_input));

  ui_set_portrait();
  dt_gfx_render(0, DT_LCD_H, spi_buffer, UI_STRIP_ROWS * DT_LCD_W, ui_flush);
}

// Test screen input: the jog and taps on the chart move a marker, as on the
// main screen in doc/ui-plan.md; hold puts it back on the dip
static void ui_test_screen_input(const ui_event_t *e) {
  int n = sweep_points;
  switch (e->type) {
    case UI_EV_STEP: {
      int m = (ui_marker < 0 ? ui_dip : ui_marker) + e->dir * e->steps;
      ui_marker = m < 0 ? 0 : m >= n ? n - 1 : m;
      plot_printf(ui_last_input, sizeof ui_last_input, "Last input: %s x%d", e->dir < 0 ? "UP" : "DOWN", e->steps);
      break;
    }
    case UI_EV_PUSH:
      plot_printf(ui_last_input, sizeof ui_last_input, "Last input: PUSH");
      break;
    case UI_EV_HOLD:
      ui_marker = -1;
      plot_printf(ui_last_input, sizeof ui_last_input, "Last input: HOLD");
      break;
    case UI_EV_TAP:
      if (e->x >= UI_CHART_X && e->x < UI_CHART_X + UI_CHART_W && e->y >= UI_CHART_Y && e->y < UI_CHART_Y + UI_CHART_H) {
        int m = (e->x - UI_CHART_X - 1) * (n - 1) / (UI_CHART_W - 3);
        ui_marker = m < 0 ? 0 : m >= n ? n - 1 : m;
      }
      plot_printf(ui_last_input, sizeof ui_last_input, "Last input: TAP %d, %d", e->x, e->y);
      break;
  }
  request_to_redraw(REDRAW_CLRSCR);
}

//*******************************************************************************
// Input layer: jog and touch to ui_event_t (from DipStick-H's dt_ui.c)
//*******************************************************************************
// The screen that gets the events (stage 3: the screen on show)
static void (*ui_screen_input)(const ui_event_t *e) = ui_test_screen_input;

static void ui_send(uint8_t type, int dir, int steps, int x, int y) {
  ui_event_t e = {type, (int8_t)dir, (uint8_t)steps, (int16_t)x, (int16_t)y};
  ui_screen_input(&e);
}

// Jog held up or down: keep stepping until it is let go. Starts after 0.4 s,
// then about 8 steps a second, 16 after a second, and bigger steps after 2 s
// and 4 s. The screen is redrawn every step; sweeps wait until it is let go.
#define JOG_HOLD_DELAY   MS2ST(400)
#define JOG_REPEAT_SLOW  MS2ST(120)
#define JOG_REPEAT_FAST  MS2ST( 60)
static void ui_jog_repeat(int d) {
  systime_t t0 = chVTGetSystemTimeX(), last = t0;
  int n = 0;
  ui_draw();
  while (get_buttons() & (BUTTON_UP | BUTTON_DOWN)) {
    chThdSleepMilliseconds(10);
    systime_t now = chVTGetSystemTimeX();
    if (now - t0 < JOG_HOLD_DELAY) continue;
    if (now - last < (n < 8 ? JOG_REPEAT_SLOW : JOG_REPEAT_FAST)) continue;
    last = now;
    ui_send(UI_EV_STEP, d, n < 24 ? 1 : n < 48 ? 3 : 8, 0, 0);
    n++;
    ui_draw();
  }
  last_button = get_buttons();                    // the release is not a new press
  last_button_down_ticks = chVTGetSystemTimeX();
}

static void ui_process_lever(void) {
  uint16_t status = ui_button_check();
  if (status & EVT_BUTTON_SINGLE_CLICK) {
    uint16_t r = ui_button_wait_release();
    if (r == EVT_BUTTON_DOWN_LONG) ui_send(UI_EV_HOLD, 0, 0, 0, 0);
    else if (r == EVT_BUTTON_SINGLE_CLICK) ui_send(UI_EV_PUSH, 0, 0, 0, 0);
  }
  // As on DipStick-H: with the ports on top, the jog's landscape UP is a step
  // down the screen (+1). get_buttons() swaps them for 'config flip 1'.
  int d = (status & EVT_UP) ? 1 : (status & EVT_DOWN) ? -1 : 0;
  if (VNA_MODE(VNA_MODE_JOG_REVERSE)) d = -d;
  if (d) {
    ui_send(UI_EV_STEP, d, 1, 0, 0);
    ui_jog_repeat(d);
  }
}

static void ui_process_touch(void) {
  int status = ui_touch_check();
  if (status == EVT_TOUCH_PRESSED || status == EVT_TOUCH_DOWN) {
    int x, y;
    ui_touch_portrait(&x, &y);
    ui_send(UI_EV_TAP, 0, 0, x, y);
    ui_draw();                                    // show it before the finger lifts
    touch_wait_release();                         // then the next touch is a new press
  }
}

void ui_process(void) {
  if (operation_requested&OP_LEVER)
    ui_process_lever();
  if (operation_requested&OP_TOUCH)
    ui_process_touch();

  touch_start_watchdog();
  operation_requested = OP_NONE;
}

// Atomically read and clear redraw requests (shell commands may set them from another thread)
uint16_t ui_take_redraw(uint16_t mask) {
  chSysLock();
  uint16_t r = redraw_request & mask;
  redraw_request&= ~r;
  chSysUnlock();
  return r;
}

// Draw what changed since the last call
void ui_draw(void) {
  uint16_t r = ui_take_redraw(~REDRAW_BACKUP);
  if (r & REDRAW_PLOT) ui_have_sweep = true;
  if (r & (REDRAW_CLRSCR | REDRAW_PLOT | REDRAW_FREQUENCY | REDRAW_CAL_STATUS))
    ui_draw_test_screen();
}

void handle_button_interrupt(uint16_t channel) {
  (void)channel;
  operation_requested|= OP_LEVER;
}

// Triggered touch interrupt call
void handle_touch_interrupt(void) {
  operation_requested|= OP_TOUCH;
}

#if HAL_USE_EXT == TRUE // Use ChibiOS EXT code (need lot of flash ~1.5k)
static void handle_button_ext(EXTDriver *extp, expchannel_t channel) {
  (void)extp;
  handle_button_interrupt((uint16_t)channel);
}

static const EXTConfig extcfg = {
  {
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_RISING_EDGE | EXT_CH_MODE_AUTOSTART | EXT_MODE_GPIOA, handle_button_ext}, // EXT1
    {EXT_CH_MODE_RISING_EDGE | EXT_CH_MODE_AUTOSTART | EXT_MODE_GPIOA, handle_button_ext}, // EXT2
    {EXT_CH_MODE_RISING_EDGE | EXT_CH_MODE_AUTOSTART | EXT_MODE_GPIOA, handle_button_ext}, // EXT3
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL}
  }
};

static void init_EXT(void) {
  extStart(&EXTD1, &extcfg);
}
#else // Use custom EXT lib, allow save flash (but need fix for different CPU)
static void init_EXT(void) {
  // Activates the EXT driver 1.
  extStart();
  ext_channel_enable(1, EXT_CH_MODE_RISING_EDGE | EXT_MODE_GPIOA);
  ext_channel_enable(2, EXT_CH_MODE_RISING_EDGE | EXT_MODE_GPIOA);
  ext_channel_enable(3, EXT_CH_MODE_RISING_EDGE | EXT_MODE_GPIOA);
}
#endif

void ui_init() {
  adc_init();
  // Activates the EXT driver 1.
  init_EXT();
  // Init touch subsystem
  touch_init();
  request_to_redraw(REDRAW_ALL);
}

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
 * Dipper input layer: jog switch, resistive touch panel and touch
 * calibration, turned into screen events for screens.c, and drawing the
 * screens it builds (dt_gfx). NanoVNA-D's landscape menus, keypads and file
 * browser have been removed.
 */

#include "nanovna.h"
#include "hal.h"
#include "screens.h"
#include <string.h>
#include <stdlib.h>

// Screen orientation. dt_gfx screens are portrait with the ports on top
// (rotation 1, MADCTL MY on the ILI9341); 'config flip 1' turns them over.
// The touch test ('touchtest') still draws landscape with lcd.c's own text.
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

// Touch calibration targets: this far in from the corners (screens.c draws them)
#define CALIBRATION_OFFSET TOUCH_CAL_OFFSET
// The least distance between the two targets' raw readings, on each axis. They
// read about 2500 to 3000 apart (DEFAULT_TOUCH_CONFIG): near opposite corners.
#define TOUCH_CAL_MIN_SPAN 1000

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

// Wait for the finger to lift, if one is down: a screen's tap may have run
// something that already waited for it (touch calibration)
static void touch_wait_lift(void) {
  if (last_touch_status)                        // touch_status() when last checked
    touch_wait_release();
}

// One target (screens.c draws it, portrait): the raw reading where the finger
// lifts, or false if the jog is pushed (skip)
static bool touch_cal_point(int n, int16_t *data) {
  screen_touch_target(n);
  ui_draw_now();
  ui_button_check();                            // forget a jog press from before
  while (true) {
    if (ui_button_check() & EVT_BUTTON_SINGLE_CLICK) { ui_button_wait_release(); return false; }
    if (ui_touch_check() == EVT_TOUCH_RELEASED) break;
    chThdSleepMilliseconds(10);
  }
  data[0] = last_touch_x;
  data[1] = last_touch_y;
  return true;
}

// Two targets, in portrait: the landscape upper left and lower right corners
// turned a quarter (top right, bottom left). A jog push skips it and keeps the
// values from before. Returns true if it ran to the end.
bool ui_touch_cal_exec(void) {
  // Started by a tap: let that finger go first, or its release would be
  // taken as the first target
  touch_wait_lift();
  int16_t before[4];
  memcpy(before, config._touch_cal, sizeof before);
  uint16_t p1 = 0, p2 = 2;
#ifdef __FLIP_DISPLAY__
  if (VNA_MODE(VNA_MODE_FLIP_DISPLAY)) {p1 = 2, p2 = 0;}
#endif
  // Two taps at about the same place (one target tapped twice) would make
  // ui_touch_position() divide by zero, or nearly: the targets again
  const int16_t *t = config._touch_cal;
  bool done;
  do
    done = touch_cal_point(0, &config._touch_cal[p1]) && touch_cal_point(1, &config._touch_cal[p2]);
  while (done && (abs(t[2] - t[0]) < TOUCH_CAL_MIN_SPAN || abs(t[3] - t[1]) < TOUCH_CAL_MIN_SPAN));
  if (!done) memcpy(config._touch_cal, before, sizeof before);
  screen_touch_target(-1);
  request_to_redraw(REDRAW_ALL);
  return done;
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
// Rendering the screen (screens.c builds it)
//*******************************************************************************
// spi_buffer holds two strips (its first rows) and the display list (the
// rest): one strip is drawn while DMA sends the other. FatFs also keeps its
// buffers there, but only between frames. A row a strip, as on DipStick-H:
// the display list then costs no RAM.
#define UI_STRIP_ROWS 1
#define UI_STRIP      (UI_STRIP_ROWS * DT_LCD_W)
#define UI_GFX_MEMORY ((SPI_BUFFER_SIZE - 2 * UI_STRIP) * sizeof(pixel_t))
_Static_assert(UI_GFX_MEMORY >= DT_GFX_MIN_MEMORY + 256, "spi_buffer has no room for the display list");
_Static_assert(UI_GFX_MEMORY == SCREEN_GFX_MEMORY, "update SCREEN_GFX_MEMORY in screens.h");

// Start sending this strip and draw the next one into the other
static uint16_t *ui_flush(int y, int h, const uint16_t *buf) {
  lcd_bulk_start(0, y, DT_LCD_W, h, buf);
  return buf == spi_buffer ? &spi_buffer[UI_STRIP] : spi_buffer;
}

//*******************************************************************************
// Input layer: jog and touch to ui_event_t (from DipStick-H's dt_ui.c)
//*******************************************************************************
static void ui_send(uint8_t type, int dir, int steps, int x, int y) {
  ui_event_t e = {type, (int8_t)dir, (uint8_t)steps, (int16_t)x, (int16_t)y};
  screen_input(&e);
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
    touch_wait_lift();                            // then the next touch is a new press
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
  // A new sweep redraws only the screens that show it (the menu and the
  // other static screens stay as they are)
  if ((r & REDRAW_PLOT) && !screen_sweep_done()) r &= ~REDRAW_PLOT;
  if (screen_battery_changed()) r |= REDRAW_BATTERY;
  if (!(r & (REDRAW_CLRSCR | REDRAW_PLOT | REDRAW_FREQUENCY | REDRAW_CAL_STATUS | REDRAW_BATTERY)))
    return;
  dt_gfx_set_memory(&spi_buffer[2 * UI_STRIP], UI_GFX_MEMORY);
  screen_build();
  ui_set_portrait();
  dt_gfx_render(0, DT_LCD_H, spi_buffer, UI_STRIP, ui_flush);
  lcd_bulk_finish();                              // the last strip is sent: spi_buffer is free
}

// Draw the screen now, before a long job in this thread (a calibration sweep)
void ui_draw_now(void) {
  request_to_redraw(REDRAW_CLRSCR);
  ui_draw();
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

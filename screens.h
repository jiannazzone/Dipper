/*
 * Dipper's screens: what is drawn and how it answers the jog and touch.
 *
 * screens.c builds a dt_gfx display list from the firmware's state and takes
 * input events; ui.c owns the hardware (jog, touch, LCD) and renders the list.
 * screens.c compiles for the H (with nanovna.h) and for the PC simulator
 * (tools/sim, with sim_env.h), so every screen can be checked on a computer.
 *
 * GPL v3 or later, same as NanoVNA-D.
 */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "dt_gfx.h"

// Input events for the screens, in portrait terms (ui.c turns jog and touch into these)
enum {
  UI_EV_STEP = 1,   // jog up / down: dir -1 = up (previous, lower), +1 = down (next, higher); steps grows while held
  UI_EV_PUSH,       // jog pushed and let go within 0.5 s: choose
  UI_EV_HOLD,       // jog push held 0.5 s: back
  UI_EV_TAP         // touch: x, y in portrait pixels; nothing more until the finger lifts
};
typedef struct { uint8_t type; int8_t dir; uint8_t steps; int16_t x, y; } ui_event_t;

// Display-list memory on the H, in bytes: what spi_buffer has left beside
// the two strips (ui.c checks it). The simulator holds the screens to it.
#define SCREEN_GFX_MEMORY 3136
// Of which dt_strdup() text gets (the rest holds the primitives and points)
#define SCREEN_TEXT_ROOM  (SCREEN_GFX_MEMORY - DT_MAX_PRIMS * DT_PRIM_BYTES - DT_MAX_POINTS * 2)

// The screen on show: build its display list (after dt_gfx_set_memory())
void screen_build(void);
// An input event for the screen on show (it asks for a redraw if it changes)
void screen_input(const ui_event_t *e);
// measured[] holds a finished sweep
bool screen_sweep_done(void);   // true if the screen on show draws the sweep
// The screen on show draws the battery but would not redraw for a new reading
bool screen_battery_changed(void);
// At start-up: first_boot when there was no saved config (first boot, #20)
void screen_init(bool first_boot);
// Touch calibration (ui.c) draws its targets through the screens: target n
// (0 top right, 1 bottom left, TOUCH_CAL_OFFSET in from the corner), -1 done
#define TOUCH_CAL_OFFSET 16
void screen_touch_target(int n);
// Draw the screen on show now, before a long job (ui.c; the simulator's own)
void ui_draw_now(void);

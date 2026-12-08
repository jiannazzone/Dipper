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

// The screen on show: build its display list (after dt_gfx_set_memory())
void screen_build(void);
// An input event for the screen on show (it asks for a redraw if it changes)
void screen_input(const ui_event_t *e);
// measured[] holds a finished sweep
void screen_sweep_done(void);

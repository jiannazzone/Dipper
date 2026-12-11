/*
 * Touch panel reading to screen position, with the screen flipped or not.
 * Pure arithmetic, so tools/sim/touch_map_test.c checks it on the host.
 *
 * GPL v3 or later, same as NanoVNA-D.
 */
#ifndef TOUCH_MAP_H
#define TOUCH_MAP_H

#include <stdbool.h>
#include <stdint.h>

// The landscape position (w x h) of raw reading (rx, ry). cal[0..1] and
// cal[2..3] are the readings at the unflipped screen's (off, off) and
// (w-1-off, h-1-off). The panel is fixed to the glass, so flipped, the same
// reading is the point opposite: ui_touch_cal_exec() stores the targets the
// other way round, and this mirrors the result.
static inline void touch_map_landscape(int rx, int ry, const int16_t cal[4], bool flip,
                                       int w, int h, int off, int *x, int *y) {
  int tx = (w - 1 - 2 * off) * (rx - cal[0]) / (cal[2] - cal[0]) + off;
  if (tx < 0) tx = 0; else if (tx >= w) tx = w - 1;
  int ty = (h - 1 - 2 * off) * (ry - cal[1]) / (cal[3] - cal[1]) + off;
  if (ty < 0) ty = 0; else if (ty >= h) ty = h - 1;
  if (flip) {
    tx = w - 1 - tx;
    ty = h - 1 - ty;
  }
  *x = tx;
  *y = ty;
}

// Portrait (ports on top, h x w) from a landscape position: a quarter turn
static inline void touch_map_portrait(int lx, int ly, int h, int *x, int *y) {
  *x = h - 1 - ly;
  *y = lx;
}

#endif

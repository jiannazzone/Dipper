// Host test for touch_map.h: calibrate, then tap, with the screen flipped
// (Settings > Screen) and not. The panel is a linear model fixed to the glass;
// the calibration stores its targets as ui_touch_cal_exec() does.
//   make test
#include <stdio.h>
#include <stdlib.h>
#include "touch_map.h"

#define W   320                              // LCD_WIDTH, LCD_HEIGHT: landscape
#define H   240
#define OFF 16                               // TOUCH_CAL_OFFSET

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

// The panel's reading at the unflipped screen's landscape pixel (px, py),
// as on an H: about 2700 counts across, starting near 600
static void panel(int px, int py, int *rx, int *ry) {
  *rx = 600 + px * 2700 / (W - 1);
  *ry = 500 + py * 2900 / (H - 1);
}

// Where a landscape pixel shown on screen lies on the glass: turned over when flipped
static void glass(int x, int y, int flip, int *px, int *py) {
  *px = flip ? W - 1 - x : x;
  *py = flip ? H - 1 - y : y;
}

// ui_touch_cal_exec(): target 0 at landscape (OFF, OFF), target 1 opposite,
// stored at cal[0] and cal[2], swapped when flipped
static void calibrate(int16_t cal[4], int flip) {
  int p1 = flip ? 2 : 0, p2 = flip ? 0 : 2;
  int px, py, rx, ry;
  glass(OFF, OFF, flip, &px, &py);
  panel(px, py, &rx, &ry);
  cal[p1] = (int16_t)rx; cal[p1 + 1] = (int16_t)ry;
  glass(W - 1 - OFF, H - 1 - OFF, flip, &px, &py);
  panel(px, py, &rx, &ry);
  cal[p2] = (int16_t)rx; cal[p2 + 1] = (int16_t)ry;
}

// A tap on landscape pixel (x, y) as shown, mapped back
static void tap(const int16_t cal[4], int flip, int x, int y, int *mx, int *my) {
  int px, py, rx, ry;
  glass(x, y, flip, &px, &py);
  panel(px, py, &rx, &ry);
  touch_map_landscape(rx, ry, cal, flip, W, H, OFF, mx, my);
}

int main(void) {
  static const int pts[][2] = {{OFF, OFF}, {W - 1 - OFF, H - 1 - OFF}, {160, 120}, {40, 200}, {300, 20}};
  for (int cal_flip = 0; cal_flip < 2; cal_flip++)
    for (int flip = 0; flip < 2; flip++) {
      // Calibrated one way, used either way: Settings > Screen needs no new calibration
      int16_t cal[4];
      calibrate(cal, cal_flip);
      for (unsigned i = 0; i < sizeof pts / sizeof pts[0]; i++) {
        int mx, my;
        tap(cal, flip, pts[i][0], pts[i][1], &mx, &my);
        if (abs(mx - pts[i][0]) > 1 || abs(my - pts[i][1]) > 1) {
          printf("FAIL cal %s, screen %s: tap (%d, %d) read (%d, %d)\n", cal_flip ? "flipped" : "normal",
                 flip ? "flipped" : "normal", pts[i][0], pts[i][1], mx, my);
          fails++;
        }
      }
    }

  // Off the calibrated span: held to the screen
  int16_t cal[4];
  calibrate(cal, 0);
  int x, y;
  touch_map_landscape(0, 0, cal, false, W, H, OFF, &x, &y);
  CHECK(x == 0 && y == 0);
  touch_map_landscape(9000, 9000, cal, true, W, H, OFF, &x, &y);
  CHECK(x == 0 && y == 0);

  // Portrait, ports on top: landscape top left is portrait top right
  touch_map_portrait(0, 0, H, &x, &y);
  CHECK(x == H - 1 && y == 0);
  touch_map_portrait(W - 1, H - 1, H, &x, &y);
  CHECK(x == 0 && y == W - 1);

  printf("touch_map: %s\n", fails ? "FAILED" : "all passed");
  return fails != 0;
}

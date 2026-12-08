/*
 * Dipper's screens, see screens.h. For now the stage 2 test screen (the main
 * SWR screen, #13, replaces it).
 *
 * GPL v3 or later, same as NanoVNA-D.
 */
#ifdef DIPPER_SIM
#include "sim_env.h"                    // tools/sim: the firmware's state, simulated
#else
#include "nanovna.h"
#endif
#include "screens.h"

//*******************************************************************************
// Test screen (replaced by the main SWR screen, #13)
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

static bool ui_have_sweep;      // measured[] holds a finished sweep
static int  ui_dip;             // lowest SWR point of the last frame
static int  ui_marker = -1;     // marker point, -1: follow the dip
static char ui_last_input[32] = "Last input: none";

// Test screen chart, in portrait pixels
#define UI_CHART_X   8
#define UI_CHART_Y 166
#define UI_CHART_W 224
#define UI_CHART_H 110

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

static void test_screen_build(void) {
  char s[40];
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

}

// Test screen input: the jog and taps on the chart move a marker, as on the
// main screen in doc/ui-plan.md; hold puts it back on the dip
static void test_screen_input(const ui_event_t *e) {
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
// The screen on show
//*******************************************************************************
void screen_build(void) { test_screen_build(); }
void screen_input(const ui_event_t *e) { test_screen_input(e); }
void screen_sweep_done(void) { ui_have_sweep = true; }

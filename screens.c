/*
 * Dipper's screens, see screens.h. Laid out as in doc/ui-plan.md and its
 * mockups: 240 x 320 portrait, ports on top.
 *
 * GPL v3 or later, same as NanoVNA-D.
 */
#ifdef DIPPER_SIM
#include "sim_env.h"                    // tools/sim: the firmware's state, simulated
#else
#include "nanovna.h"
#include "si5351.h"
#include "dipper_build.h"
#endif
#include <string.h>
#include "screens.h"
#include "bands.h"
#include "cal_check.h"

#ifndef DIPPER_SIM
// Size over speed, as in ui.c: building a display list is a small part of a
// frame (drawing the strips and sending them take the time). -O2 here cost
// about 3.9 KB of flash and 80 bytes of the sweep thread's stack.
#pragma GCC optimize ("Os")
#endif

// Themes (doc/ui-plan.md, Visual system): Dark, Daylight, Night red
typedef struct {
  dt_color_t bg, fg, dim, panel, key, accent, accent_fg, good, ok, high, grid, band, warn_bg, sel;
} theme_t;
static const theme_t themes[3] = {
  {DT_RGB(0x0B,0x0E,0x12), DT_RGB(0xF4,0xF6,0xF8), DT_RGB(0x9A,0xA4,0xAF), DT_RGB(0x15,0x1B,0x22),
   DT_RGB(0x1E,0x26,0x30), DT_RGB(0x46,0xC8,0xE8), DT_RGB(0x04,0x15,0x1B), DT_RGB(0x5B,0xE3,0x9A),
   DT_RGB(0xFF,0xC8,0x5C), DT_RGB(0xFF,0x8A,0x7A), DT_RGB(0x33,0x40,0x4D), DT_RGB(0x13,0x26,0x2E),
   DT_RGB(0x2A,0x21,0x10), DT_RGB(0x1B,0x2A,0x35)},
  {DT_RGB(0xFF,0xFF,0xFF), DT_RGB(0x0D,0x11,0x17), DT_RGB(0x4B,0x55,0x63), DT_RGB(0xEE,0xF2,0xF5),
   DT_RGB(0xE2,0xE8,0xEE), DT_RGB(0x00,0x6E,0x8C), DT_RGB(0xFF,0xFF,0xFF), DT_RGB(0x0F,0x7A,0x3E),
   DT_RGB(0x8A,0x5A,0x00), DT_RGB(0xB4,0x23,0x18), DT_RGB(0xC5,0xCD,0xD5), DT_RGB(0xE8,0xF2,0xF5),
   DT_RGB(0xFF,0xF3,0xD6), DT_RGB(0xDC,0xEE,0xF3)},
  {DT_RGB(0x00,0x00,0x00), DT_RGB(0xFF,0x7A,0x63), DT_RGB(0xE8,0x5A,0x45), DT_RGB(0x15,0x04,0x03),
   DT_RGB(0x2A,0x08,0x06), DT_RGB(0xFF,0x7A,0x63), DT_RGB(0x00,0x00,0x00), DT_RGB(0xFF,0x7A,0x63),
   DT_RGB(0xFF,0x7A,0x63), DT_RGB(0xFF,0x7A,0x63), DT_RGB(0x5A,0x1A,0x12), DT_RGB(0x1F,0x0F,0x0C),
   DT_RGB(0x2A,0x08,0x06), DT_RGB(0x2A,0x08,0x06)},
};
static const char *const theme_name[3] = {"Dark", "Daylight", "Night red"};
#define UI_THEME()  (config._ui_flags & 3)
#define UI_Z0_75()  (config._ui_flags & 4)
#define UI_COMPACT() (config._ui_flags & 8)  // SWR screen: the readout and the chart only, no details
static const theme_t *th = &themes[0];    // the theme in use, set by screen_build()

#define C_BG        (th->bg)
#define C_FG        (th->fg)
#define C_DIM       (th->dim)
#define C_PANEL     (th->panel)
#define C_KEY       (th->key)
#define C_ACCENT    (th->accent)
#define C_ACCENT_FG (th->accent_fg)
#define C_GOOD      (th->good)
#define C_OK        (th->ok)
#define C_HIGH      (th->high)
#define C_GRID      (th->grid)
#define C_BAND      (th->band)            // the accent, faint, over the background
#define C_WARN_BG   (th->warn_bg)
#define C_SEL       (th->sel)

#define Z0 50.0f                          // the calibration's impedance; SWR can be shown for 75 ohm

// Battery bars, as NanoVNA-D drew them (doc/ui-plan.md, Decisions 5)
#define BATTERY_EMPTY_MV 3200
#define BATTERY_FULL_MV  4100
#define BATTERY_LOW_MV   3300

//*******************************************************************************
// Main SWR screen (#13)
//*******************************************************************************
// Layout, in portrait pixels
#define STATUS_H   24
#define CHART_X    26                    // the SWR labels go left of it
#define CHART_W   206
#define CHART_B   258                    // plot area's bottom; the frequency labels go below it
#define CHART_Y_FULL    166              // its top under the details
#define CHART_Y_COMPACT 100              // its top in Compact, right under the readout
#define CHART_Y   chart_top
#define CHART_H   (CHART_B - chart_top)
#define SWR_TOP   3.0f                   // the chart's top: anything over it runs along the top
#define KEYS_Y    276                    // BAND, CAL, MENU
#define KEYS_H     44

enum { SCR_MAIN, SCR_GROUPS, SCR_BANDS, SCR_CAL, SCR_CAL_DONE, SCR_MENU, SCR_SCAN, SCR_SETTINGS, SCR_ABOUT,
       SCR_WELCOME, SCR_TOUCH_CHECK, SCR_CHIP, SCR_GEN_CHECK, SCR_HELP, SCR_HELP_INDEX, SCR_SCAN_PROMPT, SCR_TUNE,
       SCR_CAL_HUB, SCR_PASS, SCR_PASS_DONE, SCR_FIRST_CAL };
static uint8_t screen = SCR_MENU;        // the screen on show: power up into the menu, the root
static int  focus;                       // the highlighted tile or row
static int  group;                       // band picker: BAND_HF ...
static uint8_t picker_from = SCR_MENU;   // where the band picker goes back to
enum { PICK_SWR, PICK_TUNE, PICK_CAL };  // what picking a band does
static uint8_t picker_for = PICK_SWR;
static uint8_t cal_from = SCR_MAIN;      // where the calibration wizard goes back to
static void go(uint8_t scr, int f);
static void open_chip(uint8_t from);
static int  help_for(uint8_t scr);       // the help topic of a screen, -1 none
static void scan_begin(void);            // All-HF scan: sweep every HF band now
static void open_pass(int grp, uint8_t from, int from_focus);   // calibrate bands in one pass
static int  text_wrap(int x, int y, int w, const dt_font_t *f, dt_color_t c, int lh, const char *s);

static bool have_sweep;                  // measured[] holds a finished sweep
static int  dip;                         // lowest SWR point of the last frame
static int  marker = -1;                 // marker point, -1: follow the dip
static int  chart_top = CHART_Y_FULL;    // the SWR chart's top, by the layout in Settings

// S11 at point i for the reference impedance in Settings: as measured for
// 50 ohm; for 75, G' = ((50 - 75) + (50 + 75) G) / ((50 + 75) + (50 - 75) G)
static void gamma_at(int i, float *gr, float *gi) {
  float re = measured[0][i][0], im = measured[0][i][1];
  if (!UI_Z0_75()) { *gr = re; *gi = im; return; }
  float nr = -25.0f + 125.0f * re, ni = 125.0f * im;
  float dr = 125.0f - 25.0f * re,  di = -25.0f * im;
  float d = dr * dr + di * di;
  *gr = (nr * dr + ni * di) / d;
  *gi = (ni * dr - nr * di) / d;
}
static float gamma2(int i) {             // |S11|^2
  float re, im;
  gamma_at(i, &re, &im);
  return re * re + im * im;
}
static float swr_at(int i) {
  float g = vna_sqrtf(gamma2(i));
  if (g >= 0.999f) return 999.0f;
  return (1.0f + g) / (1.0f - g);
}

// The point of the lowest SWR (the first of equals); that SWR in *swr
static int lowest_swr(int n, float *swr) {
  int d = 0;
  float best = swr_at(0);
  for (int i = 1; i < n; i++) {
    float w = swr_at(i);
    if (w < best) { best = w; d = i; }
  }
  if (swr) *swr = best;
  return d;
}

static int chart_x(int i, int n) { return CHART_X + i * (CHART_W - 1) / (n - 1); }
static int chart_y(float swr) {          // SWR 1 at the bottom, SWR_TOP and over at the top
  if (swr > SWR_TOP) swr = SWR_TOP;
  return CHART_Y + 1 + (int)((1.0f - (swr - 1.0f) / (SWR_TOP - 1.0f)) * (CHART_H - 3) + 0.5f);
}
// Where frequency f is on the chart: on chart_x()'s scale, f0 its first
// point and f1 its last
static int chart_x_freq(uint32_t f, uint32_t f0, uint32_t f1) {
  if (f <= f0) return CHART_X;
  if (f >= f1) return CHART_X + CHART_W - 1;
  return CHART_X + (int)((float)(f - f0) * (CHART_W - 1) / (float)(f1 - f0) + 0.5f);
}

// "14.06", "5.3305", "1240": MHz with the zeros at the end dropped
static void fmt_mhz_short(char *s, int len, uint32_t f) {
  plot_printf(s, len, "%.4f", f / 1e6f);
  char *e = s; while (*e) e++;
  while (e > s && e[-1] == '0') *--e = 0;
  if (e > s && (e[-1] == '.' || e[-1] == ',')) e[-1] = 0;   // config separator: ','
}
// A frequency as the readout shows it: 3 decimals under 100 MHz, 2 under 1 GHz
static void fmt_mhz(char *s, int len, uint32_t f) {
  float m = f / 1e6f;
  plot_printf(s, len, m >= 1000.0f ? "%.1f MHz" : m >= 100.0f ? "%.2f MHz" : "%.3f MHz", m);
}
// A distance in frequency: "40 kHz", "1.25 MHz"
static void fmt_delta(char *s, int len, uint32_t d) {
  if (d >= 1000000) plot_printf(s, len, "%.2f MHz", d / 1e6f);
  else plot_printf(s, len, "%d kHz", (int)((d + 500) / 1000));
}

// The battery icon's state: bars 0-4, +8 when low; -1 no reading on this board
static int battery_state(void) {
  int mv = adc_vbat_read();                      // read every 5 s at most, cached between
  if (mv <= 0) return -1;
  int bars = (mv - BATTERY_EMPTY_MV) * 4 / (BATTERY_FULL_MV - BATTERY_EMPTY_MV) + 1;
  bars = bars < 0 ? 0 : bars > 4 ? 4 : bars;
  return bars | (mv < BATTERY_LOW_MV ? 8 : 0);
}
static int battery_shown = -1;                   // the state the screen on show drew

static void draw_battery(int x, int y) {         // x, y: top left of a 22 x 11 icon
  int st = battery_state();
  battery_shown = st;
  if (st < 0) return;                            // no battery reading on this board
  int bars = st & 7;
  bool low = st & 8;
  dt_color_t c = low ? C_HIGH : C_DIM;
  dt_frame(x, y, 19, 11, 1, c);
  dt_rect(x + 19, y + 3, 3, 5, c);
  for (int i = 0; i < bars; i++)
    dt_rect(x + 2 + i * 4, y + 2, 3, 7, low ? C_HIGH : C_FG);
}

// The chart's frequency axis: a tick and a dotted line at round frequencies
// (1, 2 or 5 x 10^k Hz apart, 18 px at least), labelled every 1st, 2nd or 5th
// tick, whichever is the closest the labels fit; MHz at the right
static void chart_freq_axis(uint32_t f0, uint32_t f1) {
  int ly = CHART_B + 4;
  int unit_l = CHART_X + CHART_W - dt_text_width(&dt_font_tiny, "MHz");
  dt_text(CHART_X + CHART_W, ly, &dt_font_tiny, C_DIM, DT_RIGHT, "MHz");
  if (f1 <= f0) return;
  static const uint8_t m125[3] = {1, 2, 5};
  uint64_t span = f1 - f0, step = 0;
  for (uint64_t p = 1000; !step && p <= 1000000000ull; p *= 10)
    for (int k = 0; k < 3 && !step; k++)
      if (p * m125[k] * CHART_W >= 18 * span) step = p * m125[k];
  if (!step) return;
  uint64_t first = (f0 + step - 1) / step * step;
  int px = (int)(step * CHART_W / span);             // ticks this far apart
  int every = 5;                                      // label every 1st, 2nd or 5th tick
  char s[16];
  int widest = 0;
  for (uint64_t f = first; f <= f1; f += step) {
    fmt_mhz_short(s, sizeof s, (uint32_t)f);
    int w = dt_text_width(&dt_font_tiny, s);
    if (w > widest) widest = w;
  }
  for (int k = 0; k < 3; k++)
    if (px * m125[k] >= widest + 8) { every = m125[k]; break; }
  int last_r = -100;
  for (uint64_t f = first; f <= f1; f += step) {
    int x = chart_x_freq((uint32_t)f, f0, f1);
    dt_vdash(x, CHART_Y, CHART_H, 1, 1, 3, C_GRID);
    dt_vline(x, CHART_B, 3, 1, C_DIM);
    if ((f / step) % every) continue;
    fmt_mhz_short(s, sizeof s, (uint32_t)f);
    int w = dt_text_width(&dt_font_tiny, s), l = x - w / 2;
    if (l < 0) l = 0;
    if (l < last_r + 6 || l + w > unit_l - 6) continue;
    dt_text(l, ly, &dt_font_tiny, C_DIM, DT_LEFT, dt_strdup(s));
    last_r = l + w;
  }
}

static void main_build(void) {
  char s[48];
  int n = sweep_points;
  uint32_t f0 = getFrequency(0), f1 = getFrequency(n - 1);
  const band_t *band = band_of_sweep(f0, f1);
  dt_gfx_begin(C_BG);

  // Status bar: band and range, calibration, battery
  dt_rect(0, 0, DT_W, STATUS_H, C_PANEL);
  int x = 6;
  const char *name = band ? band->name : "Custom";
  dt_text(x, 3, &dt_font_bold, C_ACCENT, DT_LEFT, name);
  x += dt_text_width(&dt_font_bold, name) + 6;
  char a[16], b[16];
  fmt_mhz_short(a, sizeof a, band ? band->lo : f0);
  fmt_mhz_short(b, sizeof b, band ? band->hi : f1);
  plot_printf(s, sizeof s, "%s" DT_S_ENDASH "%s", a, b);
  dt_text(x, 5, &dt_font_small, C_DIM, DT_LEFT, dt_strdup(s));
  if (!(cal_status & CALSTAT_APPLY)) {
    dt_rect(DT_W - 82, 5, 48, 15, C_OK);
    dt_text(DT_W - 58, 4, &dt_font_small, C_BG, DT_CENTER, "NO CAL");
  } else if (cal_frequency0 != f0 || cal_frequency1 != f1)  // calibrated over another range
    dt_text(DT_W - 36, 4, &dt_font_small, C_OK, DT_RIGHT, "CAL ~");
  else
    dt_text(DT_W - 36, 4, &dt_font_small, C_GOOD, DT_RIGHT, "CAL OK");
  draw_battery(DT_W - 28, 7);

  // The sweep: the dip (lowest SWR), the highest SWR, the marker
  float lo_swr = 999.0f, hi_swr = 0.0f;
  int d = 0;
  for (int i = 0; i < n; i++) {
    float w = swr_at(i);
    if (w < lo_swr) { lo_swr = w; d = i; }
    if (w > hi_swr) hi_swr = w;
  }
  dip = d;
  if (marker >= n) marker = n - 1;
  int mk = marker < 0 ? dip : marker;
  bool open = lo_swr > 10.0f;                         // nothing on PORT 1
  bool flat = hi_swr <= 2.0f && hi_swr - lo_swr < 0.1f;   // a load, or lossy coax: no dip

  // Readout: "SWR @ the frequency", dip or marker; the SWR there, its quality
  const char *at = marker < 0 ? (UI_Z0_75() ? "DIP, 75 " DT_S_OHM : "DIP") : (UI_Z0_75() ? "MARKER, 75 " DT_S_OHM : "MARKER");
  if (!have_sweep) {
    dt_text(10, 26, &dt_font_head, C_FG, DT_LEFT, "SWR");
    dt_text(10, 56, &dt_font_head, C_FG, DT_LEFT, "Sweeping" DT_S_ELLIPSIS);
  } else {
    fmt_mhz(a, sizeof a, getFrequency(mk));
    plot_printf(s, sizeof s, "SWR @ %s", a);
    dt_text(10, 26, &dt_font_head, C_FG, DT_LEFT, dt_strdup(s));
    if (10 + dt_text_width(&dt_font_head, s) + 8 + dt_text_width(&dt_font_small, at) <= DT_W - 10)
      dt_text(DT_W - 10, 30, &dt_font_small, C_DIM, DT_RIGHT, at);
    float swr = swr_at(mk);
    if (swr > 10.0f) dt_text(8, 40, &dt_font_huge, C_FG, DT_LEFT, ">10");
    else { plot_printf(s, sizeof s, "%.2f", swr); dt_text(8, 40, &dt_font_huge, C_FG, DT_LEFT, dt_strdup(s)); }
    const char *word, *note;
    dt_color_t qc;
    if (flat && marker < 0) { word = "FLAT"; note = "no dip in the sweep"; qc = C_DIM; }
    else if (swr <= 1.5f) { word = "GOOD"; note = "under 1.5:1"; qc = C_GOOD; }
    else if (swr <= 2.0f) { word = "OK"; note = "under 2:1"; qc = C_OK; }
    else if (swr <= 3.0f) { word = "HIGH"; note = "over 2:1"; qc = C_HIGH; }
    else { word = "VERY HIGH"; note = "over 3:1"; qc = C_HIGH; }
    dt_text(DT_W - 10, 52, &dt_font_head, qc, DT_RIGHT, word);
    dt_text(DT_W - 10, 73, &dt_font_small, C_DIM, DT_RIGHT, note);
  }

  chart_top = UI_COMPACT() ? CHART_Y_COMPACT : CHART_Y_FULL;
  bool details = !UI_COMPACT();

  // Details: R + jX, 2:1 width, return loss; or what an open means (in
  // Compact, where the chart starts at the details' place, in a chart corner)
  const char *dip_note = NULL;
  int dip_side = 0;
  if (have_sweep && open) {
    if (details) {
      dt_text(10, 98, &dt_font_head, C_OK, DT_LEFT, "Nothing on PORT 1?");
      dt_text(10, 120, &dt_font_small, C_DIM, DT_LEFT, "SWR is over 10 across the sweep");
    } else
      dip_note = "Nothing on PORT 1?";
  } else if (have_sweep && details) {
    static const char *const label[3] = {"R + jX", "2:1 width", "Return loss"};
    for (int r = 0; r < 3; r++) dt_text(10, 94 + r * 16, &dt_font_body, C_DIM, DT_LEFT, label[r]);
    // R + jX at the marker: Z = Z0 (1 + G) / (1 - G)
    float gr = measured[0][mk][0], gi = measured[0][mk][1];
    float den = (1.0f - gr) * (1.0f - gr) + gi * gi;
    float R = den > 1e-6f ? Z0 * (1.0f - gr * gr - gi * gi) / den : 1e6f;
    float X = den > 1e-6f ? Z0 * 2.0f * gi / den : 0.0f;
    if (R > 9999.0f || R < -9999.0f || X > 9999.0f || X < -9999.0f) plot_printf(s, sizeof s, "over 9999 " DT_S_OHM);
    else plot_printf(s, sizeof s, R >= 1000.0f || X >= 1000.0f || X <= -1000.0f ? "%.0f %s j%.0f " DT_S_OHM : "%.1f %s j%.1f " DT_S_OHM,
                     R, X < 0 ? DT_S_MINUS : "+", X < 0 ? -X : X);
    dt_text(DT_W - 10, 94, &dt_font_body, C_FG, DT_RIGHT, dt_strdup(s));

    // 2:1 width around the dip; "over" when it runs off the sweep
    if (lo_swr > 2.0f) plot_printf(s, sizeof s, "none under 2:1");
    else {
      int l = dip, r = dip;
      while (l > 0 && swr_at(l - 1) <= 2.0f) l--;
      while (r < n - 1 && swr_at(r + 1) <= 2.0f) r++;
      fmt_delta(a, sizeof a, getFrequency(r) - getFrequency(l));
      plot_printf(s, sizeof s, "%s%s", l == 0 || r == n - 1 ? "over " : "", a);
    }
    dt_text(DT_W - 10, 110, &dt_font_body, C_FG, DT_RIGHT, dt_strdup(s));

    float g2 = gamma2(mk);                       // return loss = -10 log10 |G|^2
    if (g2 < 1e-6f) plot_printf(s, sizeof s, "over 60 dB");
    else plot_printf(s, sizeof s, "%.1f dB", -vna_log10f_x_10(g2));
    dt_text(DT_W - 10, 126, &dt_font_body, C_FG, DT_RIGHT, dt_strdup(s));
  }

  // Dip line: where the dip is, relative to the sweep and the band. Compact
  // has no line: a dip out of the band or the sweep goes in the chart's top
  // corner on its side instead (dip_side -1 left, 1 right), where to move it
  if (have_sweep && !open) {
    uint32_t fd = getFrequency(dip);
    if (flat) plot_printf(s, sizeof s, "No dip: flat across the sweep");
    else if (dip == 0) { plot_printf(s, sizeof s, "Dip is below %s sweep", details ? "this" : "the"); dip_side = -1; }
    else if (dip == n - 1) { plot_printf(s, sizeof s, "Dip is above %s sweep", details ? "this" : "the"); dip_side = 1; }
    else if (!band) { fmt_mhz(a, sizeof a, fd); plot_printf(s, sizeof s, "Dip at %s", a); }
    else if (fd < band->lo) { fmt_delta(a, sizeof a, band->lo - fd); plot_printf(s, sizeof s, details ? "Dip %s below the band" : "Dip %s below band", a); dip_side = -1; }
    else if (fd > band->hi) { fmt_delta(a, sizeof a, fd - band->hi); plot_printf(s, sizeof s, details ? "Dip %s above the band" : "Dip %s above band", a); dip_side = 1; }
    else {
      uint32_t c = band->lo + (band->hi - band->lo) / 2;
      fmt_delta(a, sizeof a, fd < c ? c - fd : fd - c);
      plot_printf(s, sizeof s, "Dip in band, %s %s centre", a, fd < c ? "below" : "above");
    }
    if (details) dt_text(10, 144, &dt_font_small, C_ACCENT, DT_LEFT, dt_strdup(s));
    else if (dip_side) {
      char t[48];
      plot_printf(t, sizeof t, dip_side < 0 ? DT_S_LSAQUO " %s" : "%s " DT_S_RSAQUO, s);
      dip_note = dt_strdup(t);
    }
  }

  // Chart: the band shaded, a dashed 2:1 line, the SWR, the dip dot, the marker
  if (band) {
    int bx = chart_x_freq(band->lo, f0, f1);
    dt_rect(bx, CHART_Y, chart_x_freq(band->hi, f0, f1) + 1 - bx, CHART_H, C_BAND);
  }
  // SWR lines and their labels left of the chart: 2 dashed, the others dotted
  static const float grid_swr[4] = {1.5f, 2.0f, 2.5f, SWR_TOP};
  static const char *const grid_label[4] = {"1.5", "2", "2.5", "3+"};
  for (int k = 0; k < 4; k++) {
    int gy = chart_y(grid_swr[k]);
    dt_hdash(CHART_X, gy, CHART_W, 1, k == 1 ? 3 : 1, 3, C_GRID);
    dt_text(CHART_X - 4, gy - 5, &dt_font_tiny, k == 1 ? C_FG : C_DIM, DT_RIGHT, grid_label[k]);
  }
  dt_text(CHART_X - 4, CHART_B - 9, &dt_font_tiny, C_DIM, DT_RIGHT, "1");
  dt_hline(CHART_X, CHART_B, CHART_W, 1, C_GRID);
  chart_freq_axis(f0, f1);
  int16_t *xy = have_sweep ? dt_points(n) : NULL;
  if (xy) {
    for (int i = 0; i < n; i++) {
      xy[2 * i]     = chart_x(i, n);
      xy[2 * i + 1] = chart_y(swr_at(i));
    }
    if (dip_note) {                              // a top or bottom corner the curve keeps out of
      int w = dt_text_width(&dt_font_small, dip_note) + 4;
      int nx = dip_side < 0 ? CHART_X + 2 : CHART_X + CHART_W - 2 - w;
      int ny = CHART_Y + 2, by = CHART_B - 17;
      bool top_hit = false, bottom_hit = false;
      for (int i = 0; i < n; i++)
        if (xy[2 * i] >= nx - 2 && xy[2 * i] <= nx + w + 2) {
          if (xy[2 * i + 1] <= ny + 17) top_hit = true;
          if (xy[2 * i + 1] >= by - 2) bottom_hit = true;
        }
      if (top_hit && !bottom_hit) ny = by;
      dt_rect(nx, ny, w, 15, C_BG);              // under the curve, on a patch of background
      dt_text(nx + 2, ny, &dt_font_small, C_ACCENT, DT_LEFT, dip_note);
    }
    if (marker >= 0) dt_vline(xy[2 * mk], CHART_Y, CHART_H, 1, C_FG);
    dt_polyline(xy, n, 2, C_ACCENT);
    if (!open && !flat) dt_circle(xy[2 * dip] * 16, xy[2 * dip + 1] * 16, 3 * 16, 3, C_FG);
  }

  // Keys
  static const char *const key[3] = {"BAND", "CAL", DT_S_LSAQUO " MENU"};   // MENU: up to the menu
  for (int k = 0; k < 3; k++) {
    int kx = k * 81, kw = k == 2 ? DT_W - kx : 79;
    dt_rect(kx, KEYS_Y, kw, KEYS_H, C_KEY);
    dt_text(kx + kw / 2, KEYS_Y + 13, &dt_font_bold, C_FG, DT_CENTER, key[k]);
  }
}

static void open_cal(void);

// The menu's rows (the root: Dipper powers up here, on Band)
enum { MENU_BAND, MENU_SCAN, MENU_TUNE, MENU_CAL, MENU_SETTINGS, MENU_HELP, MENU_ROWS };

// The band picker, starting on the group of the band on show; back goes to from
static void open_band_picker(uint8_t from) {
  const band_t *b = band_of_sweep(getFrequency(0), getFrequency(sweep_points - 1));
  picker_from = from;
  picker_for = PICK_SWR;
  go(SCR_GROUPS, b ? b->group : BAND_HF);
}
// Tune: pick the band first (a real band, never All HF or a custom range)
static void open_tune_picker(void) {
  open_band_picker(SCR_MENU);
  picker_for = PICK_TUNE;
}
// Calibrate, One band: pick the band, then the wizard for it (#43)
static void open_cal_picker(void) {
  open_band_picker(SCR_CAL_HUB);
  picker_for = PICK_CAL;
}
#define HUB_ONE 5                       // the hub's "One band" row
static void picker_back(void) {
  if (picker_from == SCR_CAL_HUB) go(SCR_CAL_HUB, HUB_ONE);
  else go(picker_from, picker_from != SCR_MENU ? 0 : picker_for == PICK_TUNE ? MENU_TUNE : MENU_BAND);
}
static void tune_open_band(const band_t *b);

// Jog: the marker; push: the marker back to the dip; hold (or MENU): up to
// the menu. Tap the chart: the marker there. BAND or the band name: the band
// picker. CAL: the calibration wizard.
static void main_input(const ui_event_t *e) {
  int n = sweep_points;
  switch (e->type) {
    case UI_EV_STEP: {
      int m = (marker < 0 ? dip : marker) + e->dir * e->steps;
      marker = m < 0 ? 0 : m >= n ? n - 1 : m;
      break;
    }
    case UI_EV_PUSH:
      if (marker < 0) return;
      marker = -1;
      break;
    case UI_EV_HOLD:
      go(SCR_MENU, MENU_BAND);
      return;
    case UI_EV_TAP:
      if (e->y >= CHART_Y - 8 && e->y < CHART_Y + CHART_H + 16 && e->x >= CHART_X - 8 && e->x < CHART_X + CHART_W + 8) {
        int m = ((e->x - CHART_X) * (n - 1) + (CHART_W - 1) / 2) / (CHART_W - 1);
        marker = m < 0 ? 0 : m >= n ? n - 1 : m;
        break;
      }
      if ((e->y >= KEYS_Y && e->x < 80) || (e->y < STATUS_H && e->x < 160)) { open_band_picker(SCR_MAIN); return; }
      if (e->y >= KEYS_Y && e->x < 160) { open_cal(); return; }
      if (e->y >= KEYS_Y) go(SCR_MENU, MENU_BAND);    // MENU: up
      return;
    default:
      return;
  }
  request_to_redraw(REDRAW_CLRSCR);
}

//*******************************************************************************
// Band picker (#14): group tiles, then band tiles; picking a band sweeps it
// with its saved calibration and goes back to the main screen
//*******************************************************************************
#define TITLE_H    32
#define TILE_GAP    8
#define TILE_W    ((DT_W - 3 * TILE_GAP) / 2)        // two columns
#define GROUP_H   ((DT_H - TITLE_H - 3 * TILE_GAP) / 2)
#define BAND_H     46
#define BAND_GAP    6

static const char *const group_name[4] = {"HF", "VHF", "UHF", "Other"};

// The highlight after a jog step in a list of n: wraps at the ends
static int list_step(int f, const ui_event_t *e, int n) {
  f = (f + e->dir * e->steps) % n;
  return f < 0 ? f + n : f;
}

// Title bar: back chevron (tap it, or hold the jog), title
static void title_bar(const char *title) {
  dt_rect(0, 0, DT_W, TITLE_H, C_PANEL);
  if (!title) {                                    // the root: no way back, the name instead
    dt_text(12, 5, &dt_font_head, C_ACCENT, DT_LEFT, "Dipper");
    draw_battery(DT_W - 28, (TITLE_H - 11) / 2);   // the root has no ?: the battery there
    return;
  }
  int16_t *xy = dt_points(3);
  if (xy) {
    xy[0] = 22; xy[1] = 9; xy[2] = 15; xy[3] = 16; xy[4] = 22; xy[5] = 23;
    dt_polyline(xy, 3, 2, C_ACCENT);
  }
  dt_text(40, 7, &dt_font_bold, C_FG, DT_LEFT, title);
  if (help_for(screen) >= 0)                       // ?: this screen's help
    dt_text(DT_W - 18, 6, &dt_font_head, C_DIM, DT_CENTER, "?");
}
static bool title_help_hit(const ui_event_t *e) { return e->y < TITLE_H && e->x >= DT_W - 40; }
static bool title_back_hit(const ui_event_t *e) { return e->y < TITLE_H && e->x < 48; }
// Title bar with no way back (first boot)
static void title_plain(const char *title) {
  dt_rect(0, 0, DT_W, TITLE_H, C_PANEL);
  dt_text(12, 7, &dt_font_bold, C_FG, DT_LEFT, title);
}

static void tile(int x, int y, int w, int h, bool focused) {
  dt_rect(x, y, w, h, C_KEY);
  if (focused) dt_frame(x, y, w, h, 2, C_ACCENT);
}

// The table's bands in group g: their indices, n of them (max at most)
static int bands_in(int g, uint8_t *idx, int max) {
  int n = 0;
  for (int i = 0; i < band_count && n < max; i++)
    if (band_table[i].group == g) idx[n++] = i;
  return n;
}

static void groups_build(void) {
  dt_gfx_begin(C_BG);
  title_bar(picker_for == PICK_TUNE ? "Tune: pick a band" : picker_for == PICK_CAL ? "Calibrate: pick a band" : "Band");
  for (int g = 0; g < 4; g++) {
    int x = TILE_GAP + (g % 2) * (TILE_W + TILE_GAP), y = TITLE_H + TILE_GAP + (g / 2) * (GROUP_H + TILE_GAP);
    tile(x, y, TILE_W, GROUP_H, g == focus);
    dt_text(x + 10, y + 12, &dt_font_head, C_FG, DT_LEFT, group_name[g]);
    // Its bands, wrapped to the tile: "160m, 80m, 60m, ..."
    uint8_t idx[16]; int n = bands_in(g, idx, sizeof idx), ly = y + 38;
    char line[40] = "";
    for (int k = 0; k <= n; k++) {
      char next[40];
      if (k < n) plot_printf(next, sizeof next, line[0] ? "%s, %s" : "%s%s", line, band_table[idx[k]].name);
      if (k == n || (line[0] && dt_text_width(&dt_font_small, next) > TILE_W - 20)) {
        dt_text(x + 10, ly, &dt_font_small, C_DIM, DT_LEFT, dt_strdup(line));
        ly += 15;
        if (k < n) plot_printf(next, sizeof next, "%s", band_table[idx[k]].name);
      }
      if (k < n) memcpy(line, next, sizeof line);
    }
  }
}

static void groups_input(const ui_event_t *e) {
  switch (e->type) {
    case UI_EV_STEP: focus = list_step(focus, e, 4); break;
    case UI_EV_PUSH: group = focus; go(SCR_BANDS, -1); return;
    case UI_EV_HOLD: picker_back(); return;
    case UI_EV_TAP:
      if (title_back_hit(e)) { picker_back(); return; }
      for (int g = 0; g < 4; g++) {
        int x = TILE_GAP + (g % 2) * (TILE_W + TILE_GAP), y = TITLE_H + TILE_GAP + (g / 2) * (GROUP_H + TILE_GAP);
        if (e->x >= x && e->x < x + TILE_W && e->y >= y && e->y < y + GROUP_H) { group = g; go(SCR_BANDS, -1); return; }
      }
      return;
    default: return;
  }
  request_to_redraw(REDRAW_CLRSCR);
}

static void band_tile_pos(int k, int *x, int *y) {
  *x = TILE_GAP + (k % 2) * (TILE_W + TILE_GAP);
  *y = TITLE_H + TILE_GAP + (k / 2) * (BAND_H + BAND_GAP);
}

static void bands_build(void) {
  char s[40], a[16], b[16];
  uint8_t idx[16]; int n = bands_in(group, idx, sizeof idx);
  dt_gfx_begin(C_BG);
  plot_printf(s, sizeof s, picker_for == PICK_TUNE ? "Tune: %s bands" : picker_for == PICK_CAL ? "Calibrate: %s" : "%s bands",
              group_name[group]);
  title_bar(dt_strdup(s));
  for (int k = 0; k < n; k++) {
    const band_t *bd = &band_table[idx[k]];
    int x, y; band_tile_pos(k, &x, &y);
    tile(x, y, TILE_W, BAND_H, k == focus);
    uint32_t a0, z0; band_sweep(bd, &a0, &z0);
    bool cal = caldata_find(a0, z0, true) >= 0;    // a calibration saved for this band
    if (cal) dt_text(x + TILE_W - 8, y + 6, &dt_font_bold, C_GOOD, DT_RIGHT, "cal");
    // A long name drops to the smaller bold to clear "cal"
    bool fits = !cal || 10 + dt_text_width(&dt_font_head, bd->name) + 6 + dt_text_width(&dt_font_bold, "cal") + 8 <= TILE_W;
    dt_text(x + 10, fits ? y + 4 : y + 7, fits ? &dt_font_head : &dt_font_bold, C_FG, DT_LEFT, bd->name);
    fmt_mhz_short(a, sizeof a, bd->lo); fmt_mhz_short(b, sizeof b, bd->hi);
    plot_printf(s, sizeof s, "%s" DT_S_ENDASH "%s", a, b);
    dt_text(x + 10, y + 26, &dt_font_small, C_DIM, DT_LEFT, dt_strdup(s));
  }
}

static void pick_band(int k) {
  uint8_t idx[16]; bands_in(group, idx, sizeof idx);
  if (picker_for == PICK_TUNE) { tune_open_band(&band_table[idx[k]]); return; }
  if (picker_for == PICK_CAL) {                    // the wizard for it; back or done: the picker
    uint32_t a, z; band_sweep(&band_table[idx[k]], &a, &z);
    select_range(a, z);
    open_cal();
    cal_from = SCR_BANDS;
    return;
  }
  uint32_t a, z; band_sweep(&band_table[idx[k]], &a, &z);
  select_range(a, z);
  have_sweep = false;                              // "Sweeping..." until the new sweep is in
  marker = -1;
  go(SCR_MAIN, 0);
}

static void bands_input(const ui_event_t *e) {
  uint8_t idx[16]; int n = bands_in(group, idx, sizeof idx);
  switch (e->type) {
    case UI_EV_STEP: focus = list_step(focus, e, n); break;
    case UI_EV_PUSH: pick_band(focus); return;
    case UI_EV_HOLD: go(SCR_GROUPS, group); return;
    case UI_EV_TAP:
      if (title_back_hit(e)) { go(SCR_GROUPS, group); return; }
      for (int k = 0; k < n; k++) {
        int x, y; band_tile_pos(k, &x, &y);
        if (e->x >= x && e->x < x + TILE_W && e->y >= y && e->y < y + BAND_H) { pick_band(k); return; }
      }
      return;
    default: return;
  }
  request_to_redraw(REDRAW_CLRSCR);
}

//*******************************************************************************
// Calibration wizard (#16): OPEN, SHORT, LOAD on PORT 1 for the sweep on
// show, each checked for the wrong part, then saved in the range's flash slot
//*******************************************************************************
static const uint8_t cal_order[3] = {CAL_OPEN, CAL_SHORT, CAL_LOAD};
static const char *const part_name[3] = {"LOAD", "OPEN", "SHORT"};   // by CAL_LOAD ...
static int  cal_step;                    // 0..2: cal_order[cal_step] is next
static int  cal_wrong = -1;              // what the last part read as, if not the part asked for
static bool cal_measuring;               // the sweep for a part is running
static bool cal_touched;                 // something was measured: back restores the saved calibration

static void open_cal(void) {
  cal_step = 0; cal_wrong = -1; cal_measuring = false; cal_touched = false;
  cal_from = SCR_MAIN;
  go(SCR_CAL, 0);
}

// Leaving the wizard: where it came from (the picker: the band highlighted)
static void cal_leave(void) {
  go(cal_from, cal_from == SCR_BANDS ? -1 : 0);
}

static bool sweep_is_all_hf(void) {
  return getFrequency(0) == ALL_HF_START && getFrequency(sweep_points - 1) == ALL_HF_STOP;
}

static const char *range_name(void) {
  if (sweep_is_all_hf()) return "All HF";
  const band_t *b = band_of_sweep(getFrequency(0), getFrequency(sweep_points - 1));
  return b ? b->name : "Custom range";
}

// "13.895-14.455 MHz, 101 points"
static void fmt_sweep(char *s, int len) {
  char a[16], b[16];
  fmt_mhz_short(a, sizeof a, getFrequency(0));
  fmt_mhz_short(b, sizeof b, getFrequency(sweep_points - 1));
  plot_printf(s, len, "%s" DT_S_ENDASH "%s MHz " DT_S_MIDDOT " %d points", a, b, sweep_points);
}

static void soft_key(int x, int w, const char *label, bool main, bool focused) {
  dt_rect(x, KEYS_Y, w, KEYS_H, main ? C_ACCENT : C_KEY);
  if (focused) dt_frame(x, KEYS_Y, w, KEYS_H, 2, main ? C_FG : C_ACCENT);
  dt_text(x + w / 2, KEYS_Y + 13, &dt_font_bold, main ? C_ACCENT_FG : C_FG, DT_CENTER, label);
}

// The H's top edge from y0, PORT 1 on the right, and the part going onto it
// (72 px tall; compact: 52, for the pass)
static void port_drawing(int y0, const char *part, bool compact) {
  int box = compact ? 18 : 20, arrow = compact ? 6 : 10, conn = y0 + box + arrow + 2;
  int body = conn + (compact ? 5 : 8), bh = compact ? 21 : 32;
  dt_rect(20, body, 200, bh, C_PANEL);
  dt_frame(20, body, 200, bh, 1, C_GRID);
  dt_rect(68, conn, 16, body - conn + 1, C_GRID);
  dt_rect(156, conn, 16, body - conn + 1, C_ACCENT);
  dt_text(76, body + (bh - 15) / 2, &dt_font_small, C_DIM, DT_CENTER, "PORT 2");
  dt_text(164, body + (bh - 15) / 2, &dt_font_small, C_ACCENT, DT_CENTER, "PORT 1");
  dt_rect(134, y0, 60, box, C_KEY);
  dt_frame(134, y0, 60, box, 1, C_ACCENT);
  dt_text(164, y0 + (box - 17) / 2 + 1, &dt_font_bold, C_FG, DT_CENTER, part);
  dt_vline(163, y0 + box, arrow, 2, C_ACCENT);
  int16_t *xy = dt_points(3);
  int tip = y0 + box + arrow;
  if (xy) { xy[0] = 159; xy[1] = tip - 5; xy[2] = 164; xy[3] = tip; xy[4] = 169; xy[5] = tip - 5; dt_polyline(xy, 3, 2, C_ACCENT); }
}

static void cal_build(void) {
  char s[48];
  dt_gfx_begin(C_BG);
  plot_printf(s, sizeof s, "Calibrate %s", range_name());
  title_bar(dt_strdup(s));

  // Pills: done in green, the one to measure in the accent
  for (int i = 0; i < 3; i++) {
    int x = 10 + i * 75;
    bool now = i == cal_step, done = i < cal_step;
    dt_rect(x, 40, 70, 22, now ? C_ACCENT : C_KEY);
    dt_text(x + 35, 42, &dt_font_bold, now ? C_ACCENT_FG : done ? C_GOOD : C_DIM, DT_CENTER, part_name[cal_order[i]]);
  }

  const char *part = part_name[cal_order[cal_step]];
  port_drawing(72, part, false);

  // What to do
  plot_printf(s, sizeof s, "%s on PORT 1", part);
  dt_text(10, 156, &dt_font_head, C_FG, DT_LEFT, dt_strdup(s));
  fmt_sweep(s, sizeof s);
  dt_text(10, 196, &dt_font_small, C_DIM, DT_LEFT, dt_strdup(s));
  if (cal_measuring) {
    dt_text(10, 178, &dt_font_body, C_ACCENT, DT_LEFT, "Measuring" DT_S_ELLIPSIS);
  } else if (cal_wrong < 0) {
    dt_text(10, 178, &dt_font_body, C_DIM, DT_LEFT, "Screw it on, then MEASURE.");
  } else {
    // The part reads like another one
    dt_rect(8, 216, DT_W - 16, 52, C_WARN_BG);
    plot_printf(s, sizeof s, "Reads like a%s %s, not a%s %s.", cal_wrong == CAL_OPEN ? "n" : "", part_name[cal_wrong],
                cal_order[cal_step] == CAL_OPEN ? "n" : "", part);
    dt_text(16, 222, &dt_font_bold, C_OK, DT_LEFT, dt_strdup(s));
    dt_text(16, 244, &dt_font_body, C_FG, DT_LEFT, "Check the part on PORT 1.");
  }

  // Keys
  if (cal_wrong >= 0 && !cal_measuring) {
    soft_key(0, 119, "TRY AGAIN", false, focus == 0);
    soft_key(121, DT_W - 121, "USE IT ANYWAY", true, focus == 1);
  } else {
    plot_printf(s, sizeof s, cal_measuring ? "MEASURING" DT_S_ELLIPSIS : "MEASURE %s", part);
    soft_key(0, DT_W, dt_strdup(s), !cal_measuring, false);
  }
}

static void cal_next(void) {
  cal_wrong = -1;
  focus = 0;
  if (++cal_step < 3) return;
  cal_done();                                       // error terms from the three parts
  freq_t a = cal_frequency0, z = cal_frequency1;
  caldata_save(caldata_slot_for(a, z));
  select_range(a, z);                               // and sweep with it as saved
  have_sweep = false;
  go(SCR_CAL_DONE, 0);
}

static void cal_measure(void) {
  int type = cal_order[cal_step];
  cal_measuring = true;
  ui_draw_now();                                    // "Measuring..." while the sweep runs
  cal_collect(type);
  cal_measuring = false;
  cal_touched = true;
  int r = cal_reads_as((const float (*)[2])cal_data[type], sweep_points,
                       cal_step > 0 ? (const float (*)[2])cal_data[CAL_OPEN] : NULL, getFrequency(0));
  if (r != CAL_READS_UNKNOWN && r != type) { cal_wrong = r; focus = 0; }
  else cal_next();
}

static void cal_back(void) {
  if (cal_touched) {                                // put the saved calibration back
    select_range(getFrequency(0), getFrequency(sweep_points - 1));
    have_sweep = false;
  }
  cal_leave();
}

static void cal_input(const ui_event_t *e) {
  bool wrong = cal_wrong >= 0;
  switch (e->type) {
    case UI_EV_STEP:
      if (!wrong) return;
      focus = list_step(focus, e, 2);
      break;
    case UI_EV_PUSH:
      if (!wrong) { cal_measure(); break; }
      if (focus == 0) cal_measure(); else cal_next();
      break;
    case UI_EV_HOLD: cal_back(); return;
    case UI_EV_TAP:
      if (title_back_hit(e)) { cal_back(); return; }
      if (e->y < KEYS_Y) return;
      if (!wrong || e->x < 120) cal_measure(); else cal_next();
      break;
    default: return;
  }
  request_to_redraw(REDRAW_CLRSCR);
}

static void cal_done_build(void) {
  char s[48];
  dt_gfx_begin(C_BG);
  dt_circle(120 * 16, 90 * 16, 26 * 16, 3, C_GOOD);
  int16_t *xy = dt_points(3);
  if (xy) { xy[0] = 107; xy[1] = 91; xy[2] = 116; xy[3] = 100; xy[4] = 133; xy[5] = 81; dt_polyline(xy, 3, 4, C_GOOD); }
  plot_printf(s, sizeof s, "%s calibrated", range_name());
  dt_text(DT_W / 2, 134, &dt_font_head, C_FG, DT_CENTER, dt_strdup(s));
  fmt_sweep(s, sizeof s);
  dt_text(DT_W / 2, 160, &dt_font_small, C_DIM, DT_CENTER, dt_strdup(s));
  dt_text(DT_W / 2, 186, &dt_font_body, C_FG, DT_CENTER, "Saved. It loads whenever");
  const band_t *b = band_of_sweep(getFrequency(0), getFrequency(sweep_points - 1));
  if (sweep_is_all_hf()) plot_printf(s, sizeof s, "an HF band has none of its own.");
  else if (b) plot_printf(s, sizeof s, "you pick %s.", b->name);
  else plot_printf(s, sizeof s, "you sweep this range.");
  dt_text(DT_W / 2, 204, &dt_font_body, C_FG, DT_CENTER, dt_strdup(s));
  soft_key(0, DT_W, "DONE", true, false);
}

static void cal_done_input(const ui_event_t *e) {
  if (e->type == UI_EV_PUSH || e->type == UI_EV_HOLD || (e->type == UI_EV_TAP && e->y >= KEYS_Y)) {
    cal_leave();
  }
}

//*******************************************************************************
// Calibrate (#43): the hub, from the menu. Every band, or one group, in one
// pass (OPEN on all of them, then SHORT, then LOAD), or one band with the
// wizard. CAL on the main screen is the shortcut for the band on show.
//*******************************************************************************
#define HUB_ROWS  6
#define HUB_ROW_H 44
static const char *const hub_label[HUB_ROWS] = {"Every band", "HF bands", "VHF bands", "UHF bands", "Other", ("One band" DT_S_ELLIPSIS)};

static void cal_hub_build(void) {
  char s[24];
  dt_gfx_begin(C_BG);
  title_bar("Calibrate");
  int have[4] = {0}, all[4] = {0};                  // bands with their own calibration, by group
  for (int i = 0; i < band_count; i++) {
    uint32_t a, z; band_sweep(&band_table[i], &a, &z);
    all[band_table[i].group]++;
    if (caldata_find(a, z, true) >= 0) have[band_table[i].group]++;
  }
  for (int r = 0; r < HUB_ROWS; r++) {
    int y = TITLE_H + r * HUB_ROW_H;
    if (r == focus) { dt_rect(0, y, DT_W, HUB_ROW_H, C_SEL); dt_rect(0, y, 3, HUB_ROW_H, C_ACCENT); }
    dt_text(14, y + (r == 0 || r == HUB_ONE ? 4 : 11), &dt_font_head, C_FG, DT_LEFT, hub_label[r]);
    if (r == 0) dt_text(14, y + 25, &dt_font_small, C_DIM, DT_LEFT, "OPEN, SHORT, LOAD once for all");
    if (r == HUB_ONE) dt_text(14, y + 25, &dt_font_small, C_DIM, DT_LEFT, "pick it, then OPEN, SHORT, LOAD");
    if (r < HUB_ONE) {
      int h = 0, n = 0;
      for (int g = 0; g < 4; g++) if (r == 0 || g == r - 1) { h += have[g]; n += all[g]; }
      plot_printf(s, sizeof s, "%d of %d", h, n);
      dt_text(DT_W - 12, y + 14, &dt_font_bold, h == n ? C_GOOD : C_DIM, DT_RIGHT, dt_strdup(s));
    }
    dt_hline(0, y + HUB_ROW_H - 1, DT_W, 1, C_PANEL);
  }
}

static void cal_hub_choose(int r) {
  if (r == HUB_ONE) open_cal_picker();
  else open_pass(r - 1, SCR_CAL_HUB, r);           // r 0: every band (group -1)
}

static void cal_hub_input(const ui_event_t *e) {
  switch (e->type) {
    case UI_EV_STEP: focus = list_step(focus, e, HUB_ROWS); break;
    case UI_EV_PUSH: cal_hub_choose(focus); return;
    case UI_EV_HOLD: go(SCR_MENU, MENU_CAL); return;
    case UI_EV_TAP:
      if (title_back_hit(e)) { go(SCR_MENU, MENU_CAL); return; }
      if (e->y >= TITLE_H && e->y < TITLE_H + HUB_ROWS * HUB_ROW_H) {
        focus = (e->y - TITLE_H) / HUB_ROW_H;
        cal_hub_choose(focus);
      }
      return;
    default: return;
  }
  request_to_redraw(REDRAW_CLRSCR);
}

// The pass. Each band's raw readings wait in a flash slot of their own,
// staged (never counted as a calibration) until its LOAD is in; then its
// error terms are worked out and saved there, and its old calibration goes.
// With too few free slots a band is staged in its own slot (its old
// calibration is then lost if the pass stops part-way), or in the slot of
// the calibration saved longest ago. The screen says so before it starts.
#define PASS_MAX     24
#define PASS_POINTS  SWEEP_POINTS_MAX   // a band's sweep, saved with its calibration
// Each part is measured at the stored points only: CAL_STORE_POINTS over the
// band's range are the same frequencies as every other of PASS_POINTS (see
// getFrequency()), so the error terms land on the band's sweep as if measured
// at 101, in half the time
_Static_assert(PASS_POINTS - 1 == 2 * (CAL_STORE_POINTS - 1), "stored points are every other point of a band's sweep");
static uint8_t pass_band[PASS_MAX];      // band_table indices, one per sweep range
static int8_t  pass_slot[PASS_MAX];      // where each band is staged, then saved
static int8_t  pass_old[PASS_MAX];       // its calibration before, -1 none (erased when the new one is in)
static int     pass_n, pass_grp;         // bands; their group, -1 every band
static int     pass_part;                // 0..2: cal_order[pass_part] is being measured
static int     pass_at;                  // the band to measure next, in this part
static int     pass_wrong = -1;          // what band pass_at read as, if not the part asked for
static bool    pass_busy;                // measuring
static int     pass_inplace, pass_evict; // bands staged in their own slot; other calibrations replaced
static int     pass_saved;               // bands calibrated, at the end
static uint8_t pass_from;                // the hub, or All-HF scan (its prompt or results)
static int     pass_from_focus;
static freq_t  pass_ret_f0, pass_ret_f1; // the range swept before
static uint16_t pass_ret_points;         // and its points (a part is measured at CAL_STORE_POINTS)
static float   pass_raw[CAL_STORE_POINTS][2], pass_open[CAL_STORE_POINTS][2];

// Back to the range swept before: its points first, as select_range() keeps
// them for a range with no calibration
static void pass_return_range(void) {
  sweep_points = pass_ret_points;
  select_range(pass_ret_f0, pass_ret_f1);         // its calibration loaded, if it has one
}

static void open_pass(int grp, uint8_t from, int from_focus) {
  pass_grp = grp; pass_from = from; pass_from_focus = from_focus;
  pass_ret_f0 = getFrequency(0); pass_ret_f1 = getFrequency(sweep_points - 1);
  pass_ret_points = sweep_points;
  pass_n = 0;
  for (int i = 0; i < band_count && pass_n < PASS_MAX; i++) {
    if (grp >= 0 && band_table[i].group != grp) continue;
    uint32_t a, z, a2, z2; band_sweep(&band_table[i], &a, &z);
    bool dup = false;                              // 33cm and LoRa 915 share a sweep: once
    for (int k = 0; k < pass_n; k++) { band_sweep(&band_table[pass_band[k]], &a2, &z2); dup |= a2 == a && z2 == z; }
    if (!dup) pass_band[pass_n++] = i;
  }
  // Slots: the bands' own calibrations stay put; staging takes free slots first
  uint32_t taken = 0;
  for (int k = 0; k < pass_n; k++) {
    uint32_t a, z; band_sweep(&band_table[pass_band[k]], &a, &z);
    pass_old[k] = caldata_find(a, z, true);
    if (pass_old[k] >= 0) taken |= 1u << pass_old[k];
  }
  // Bands with no calibration need a free slot (or the oldest calibration's);
  // bands with one get the free slots left over, or else their own
  pass_inplace = pass_evict = 0;
  for (int k = 0; k < pass_n; k++) {
    if (pass_old[k] >= 0) continue;
    int s = caldata_slot_free(taken);
    if (s < 0) { s = caldata_slot_oldest(taken); if (s >= 0) pass_evict++; }
    pass_slot[k] = s;
    if (s >= 0) taken |= 1u << s;
  }
  for (int k = 0; k < pass_n; k++) {
    if (pass_old[k] < 0) continue;
    int s = caldata_slot_free(taken);
    if (s < 0) { s = pass_old[k]; pass_inplace++; }
    pass_slot[k] = s;
    taken |= 1u << s;
  }
  pass_part = 0; pass_at = 0; pass_wrong = -1; pass_busy = false;
  go(SCR_PASS, 0);
}

static void pass_leave(bool done) {
  pass_return_range();
  have_sweep = false;
  if (done && (pass_from == SCR_SCAN || pass_from == SCR_SCAN_PROMPT)) scan_begin();
  else go(pass_from, pass_from_focus);
}

// After the LOAD: each band's error terms, from its three staged readings
static void pass_finish(void) {
  pass_saved = 0;
  for (int k = 0; k < pass_n; k++) {
    uint32_t a, z; band_sweep(&band_table[pass_band[k]], &a, &z);
    if (pass_slot[k] < 0) continue;
    bool ok = true;
    for (int t = 0; t < CAL_TYPE_COUNT; t++)
      ok &= caldata_staged(pass_slot[k], a, z, t, cal_data[t]) == 0;
    if (!ok) continue;
    cal_compute_save(a, z, PASS_POINTS, pass_slot[k]);
    if (pass_old[k] >= 0 && pass_old[k] != pass_slot[k]) caldata_erase(pass_old[k]);
    pass_saved++;
  }
  pass_return_range();
  have_sweep = false;
  go(SCR_PASS_DONE, 0);
}

static void pass_stage(void) {                     // keep pass_raw for band pass_at
  uint32_t a, z; band_sweep(&band_table[pass_band[pass_at]], &a, &z);
  if (pass_slot[pass_at] >= 0) caldata_stage(pass_slot[pass_at], a, z, cal_order[pass_part], (const float (*)[2])pass_raw);
  pass_at++;
}

// Measure the part on PORT 1 on each band from pass_at on; stop at a wrong part
static void pass_measure(void) {
  int type = cal_order[pass_part];
  pass_wrong = -1;
  while (pass_at < pass_n) {
    pass_busy = true;
    ui_draw_now();                                 // "Measuring 40m, 4 of 10..."
    uint32_t a, z; band_sweep(&band_table[pass_band[pass_at]], &a, &z);
    cal_measure_raw(a, z, CAL_STORE_POINTS, type);
    memcpy(pass_raw, cal_data[type], sizeof pass_raw);
    const float (*open)[2] = NULL;                 // against this band's OPEN, once it is in
    if (pass_part > 0 && pass_slot[pass_at] >= 0 && caldata_staged(pass_slot[pass_at], a, z, CAL_OPEN, pass_open) == 0)
      open = (const float (*)[2])pass_open;
    int r = cal_reads_as((const float (*)[2])pass_raw, CAL_STORE_POINTS, open, a);
    pass_busy = false;
    if (r != CAL_READS_UNKNOWN && r != type) { pass_wrong = r; focus = 0; return; }
    pass_stage();
  }
  pass_at = 0;
  if (++pass_part == 3) pass_finish();
}

static void pass_build(void) {
  char s[48];
  dt_gfx_begin(C_BG);
  plot_printf(s, sizeof s, pass_grp < 0 ? "Calibrate: every band" : "Calibrate: %s bands", pass_grp < 0 ? "" : group_name[pass_grp]);
  title_bar(dt_strdup(s));
  for (int i = 0; i < 3; i++) {                    // pills, as the wizard's
    int x = 10 + i * 75;
    bool now = i == pass_part, done = i < pass_part;
    dt_rect(x, 40, 70, 22, now ? C_ACCENT : C_KEY);
    dt_text(x + 35, 42, &dt_font_bold, now ? C_ACCENT_FG : done ? C_GOOD : C_DIM, DT_CENTER, part_name[cal_order[i]]);
  }
  const char *part = part_name[cal_order[pass_part]];
  bool wrong = pass_wrong >= 0 && !pass_busy;
  if (wrong) {                                     // in place of the drawing
    dt_rect(8, 66, DT_W - 16, 50, C_WARN_BG);
    plot_printf(s, sizeof s, "%s reads like a%s %s.", band_table[pass_band[pass_at]].name,
                pass_wrong == CAL_OPEN ? "n" : "", part_name[pass_wrong]);
    dt_text(16, 72, &dt_font_bold, C_OK, DT_LEFT, dt_strdup(s));
    dt_text(16, 93, &dt_font_body, C_FG, DT_LEFT, "Check the part on PORT 1.");
  } else
    port_drawing(66, part, true);
  plot_printf(s, sizeof s, "%s on PORT 1", part);
  dt_text(10, 122, &dt_font_head, C_FG, DT_LEFT, dt_strdup(s));
  if (pass_busy) plot_printf(s, sizeof s, "Measuring %s, %d of %d" DT_S_ELLIPSIS, band_table[pass_band[pass_at]].name, pass_at + 1, pass_n);
  else if (pass_at) plot_printf(s, sizeof s, "%d of %d measured", pass_at, pass_n);
  else plot_printf(s, sizeof s, "Screw it on, then MEASURE: %d bands.", pass_n);
  dt_text(10, 143, &dt_font_body, pass_busy ? C_ACCENT : C_DIM, DT_LEFT, dt_strdup(s));

  // The bands: measured for this part in green, the one measuring in the accent
  for (int k = 0; k < pass_n; k++) {
    dt_color_t c = k < pass_at ? C_GOOD : k == pass_at && pass_busy ? C_ACCENT : k == pass_at && pass_wrong >= 0 ? C_OK : C_DIM;
    dt_text(12 + (k % 4) * 56, 164 + (k / 4) * 15, &dt_font_small, c, DT_LEFT, band_table[pass_band[k]].name);
  }

  if (wrong) {
    soft_key(0, 119, "TRY AGAIN", false, focus == 0);
    soft_key(121, DT_W - 121, "USE IT ANYWAY", true, focus == 1);
    return;
  }
  if (pass_part == 0 && pass_at == 0 && (pass_inplace || pass_evict)) {   // before it starts
    if (pass_inplace)
      plot_printf(s, sizeof s, "Stopping part-way loses %d bands' old ones.", pass_inplace);
    else
      plot_printf(s, sizeof s, "Replaces %d older calibrations, for room.", pass_evict);
    dt_text(10, 258, &dt_font_small, C_OK, DT_LEFT, dt_strdup(s));
  }
  plot_printf(s, sizeof s, pass_busy ? "MEASURING" DT_S_ELLIPSIS : "MEASURE %s", part);
  soft_key(0, DT_W, dt_strdup(s), !pass_busy, false);
}

static void pass_input(const ui_event_t *e) {
  bool wrong = pass_wrong >= 0;
  switch (e->type) {
    case UI_EV_STEP: if (!wrong) return; focus = list_step(focus, e, 2); break;
    case UI_EV_PUSH:
      if (wrong && focus == 1) { pass_wrong = -1; pass_stage(); }   // USE IT ANYWAY: keep it, go on
      pass_measure();
      break;
    case UI_EV_HOLD: pass_leave(false); return;
    case UI_EV_TAP:
      if (title_back_hit(e)) { pass_leave(false); return; }
      if (e->y < KEYS_Y) return;
      if (wrong && e->x >= 120) { pass_wrong = -1; pass_stage(); }
      pass_measure();
      break;
    default: return;
  }
  if (screen == SCR_PASS) request_to_redraw(REDRAW_CLRSCR);
}

static void pass_done_build(void) {
  char s[48];
  dt_gfx_begin(C_BG);
  dt_circle(120 * 16, 90 * 16, 26 * 16, 3, C_GOOD);
  int16_t *xy = dt_points(3);
  if (xy) { xy[0] = 107; xy[1] = 91; xy[2] = 116; xy[3] = 100; xy[4] = 133; xy[5] = 81; dt_polyline(xy, 3, 4, C_GOOD); }
  if (pass_grp < 0) plot_printf(s, sizeof s, "%d bands calibrated", pass_saved);
  else plot_printf(s, sizeof s, "%d %s bands calibrated", pass_saved, group_name[pass_grp]);
  dt_text(DT_W / 2, 134, &dt_font_head, C_FG, DT_CENTER, dt_strdup(s));
  dt_text(DT_W / 2, 164, &dt_font_body, C_FG, DT_CENTER, "Each has its own calibration,");
  dt_text(DT_W / 2, 182, &dt_font_body, C_FG, DT_CENTER, "loaded when you pick it.");
  soft_key(0, DT_W, "DONE", true, false);
}

static void pass_done_input(const ui_event_t *e) {
  if (e->type == UI_EV_PUSH || e->type == UI_EV_HOLD || (e->type == UI_EV_TAP && e->y >= KEYS_Y))
    pass_leave(true);
}

//*******************************************************************************
// Menu: the root, where Dipper powers up (doc/ui-plan.md).
//*******************************************************************************
#define ROW_H 48
static void open_scan(void);
static const char *const menu_label[MENU_ROWS] = {"Band", "All-HF scan", "Tune", "Calibrate", "Settings", "Help"};
static const char *const menu_note[MENU_ROWS]  = {"HF, VHF, UHF, Other", "best SWR in every HF band",
                                                  "one frequency, live",
                                                  "every band, a group, or one",
                                                  "theme, 50 / 75 " DT_S_OHM ", generator, jog, touch",
                                                  "a page for each screen"};

static void menu_build(void) {
  dt_gfx_begin(C_BG);
  title_bar(NULL);
  for (int r = 0; r < MENU_ROWS; r++) {
    int y = TITLE_H + r * ROW_H;
    if (r == focus) { dt_rect(0, y, DT_W, ROW_H, C_SEL); dt_rect(0, y, 3, ROW_H, C_ACCENT); }
    dt_text(14, y + 6, &dt_font_head, C_FG, DT_LEFT, menu_label[r]);
    dt_text(14, y + 28, &dt_font_small, C_DIM, DT_LEFT, menu_note[r]);
    dt_hline(0, y + ROW_H - 1, DT_W, 1, C_PANEL);
  }
}

static void menu_choose(int r) {
  switch (r) {
    case MENU_BAND:       open_band_picker(SCR_MENU); break;
    case MENU_TUNE:       open_tune_picker(); break;
    case MENU_CAL:        go(SCR_CAL_HUB, 0); break;
    case MENU_SCAN:       open_scan(); break;
    case MENU_SETTINGS:   go(SCR_SETTINGS, 0); break;
    case MENU_HELP:       go(SCR_HELP_INDEX, 0); break;
  }
}

static void menu_input(const ui_event_t *e) {
  switch (e->type) {
    case UI_EV_STEP: focus = list_step(focus, e, MENU_ROWS); break;
    case UI_EV_PUSH: menu_choose(focus); return;
    case UI_EV_TAP:                                 // the root: hold and the title bar do nothing
      if (e->y >= TITLE_H && e->y < TITLE_H + MENU_ROWS * ROW_H) menu_choose((e->y - TITLE_H) / ROW_H);
      return;
    default: return;
  }
  request_to_redraw(REDRAW_CLRSCR);
}

//*******************************************************************************
// All-HF scan (#17): each HF band swept in turn, with its own calibration or
// All HF's (select_range), one row per band with its best SWR and where.
// Then the range swept before comes back.
//*******************************************************************************
#define SCAN_MAX   12
#define SCAN_Y     52                    // first row
#define SCAN_ROW_H 20
static uint8_t scan_band[SCAN_MAX];      // band_table indices
static int     scan_n;                   // HF bands
static int     scan_at;                  // the band being swept; scan_n: done
static float   scan_swr[SCAN_MAX];
static freq_t  scan_freq[SCAN_MAX];
static bool    scan_nocal[SCAN_MAX];
static freq_t  scan_ret_f0, scan_ret_f1; // the range swept before

static void scan_sweep_band(int k) {
  uint32_t a, z;
  band_sweep(&band_table[scan_band[k]], &a, &z);
  select_range(a, z);
}

static void scan_start(void) {
  scan_at = 0;
  scan_sweep_band(0);
  request_to_redraw(REDRAW_CLRSCR);
}

// HF bands with no calibration to use: neither their own nor one covering
// them (All HF)
static uint8_t scan_bare[SCAN_MAX];
static int     scan_n_bare;

static void scan_begin(void) {
  go(SCR_SCAN, scan_n);                             // STOP highlighted while it runs
  scan_start();
}

static void open_scan(void) {
  scan_n = bands_in(BAND_HF, scan_band, SCAN_MAX);
  scan_at = scan_n;                                 // not scanning yet
  scan_ret_f0 = getFrequency(0); scan_ret_f1 = getFrequency(sweep_points - 1);
  scan_n_bare = 0;
  for (int k = 0; k < scan_n; k++) {
    uint32_t a, z;
    band_sweep(&band_table[scan_band[k]], &a, &z);
    if (caldata_find(a, z, false) < 0) scan_bare[scan_n_bare++] = scan_band[k];
  }
  if (scan_n_bare) go(SCR_SCAN_PROMPT, 1);          // ask first; CALIBRATE highlighted
  else scan_begin();
}

// A sweep of band scan_at is in: note its best SWR, sweep the next band
static void scan_sweep_done(void) {
  int d = lowest_swr(sweep_points, &scan_swr[scan_at]);
  scan_freq[scan_at] = getFrequency(d);
  scan_nocal[scan_at] = !(cal_status & CALSTAT_APPLY);
  if (++scan_at < scan_n) scan_sweep_band(scan_at);
  else { select_range(scan_ret_f0, scan_ret_f1); have_sweep = false; focus = 0; }
  request_to_redraw(REDRAW_CLRSCR);
}

static void scan_stop(void) {                       // leaving mid-scan: the range swept before
  if (scan_at < scan_n) { scan_at = scan_n; select_range(scan_ret_f0, scan_ret_f1); have_sweep = false; }
}

static void scan_build(void) {
  char s[24];
  dt_gfx_begin(C_BG);
  title_bar(scan_at < scan_n ? "All-HF scan" DT_S_ELLIPSIS : "All-HF scan");
  dt_text(8, 35, &dt_font_small, C_DIM, DT_LEFT, "BAND");
  dt_text(56, 35, &dt_font_small, C_DIM, DT_LEFT, "BEST SWR");
  dt_text(DT_W - 8, 35, &dt_font_small, C_DIM, DT_RIGHT, "AT MHz");
  for (int k = 0; k < scan_n; k++) {
    int y = SCAN_Y + k * SCAN_ROW_H;
    if (k == focus || k == scan_at) dt_rect(0, y, DT_W, SCAN_ROW_H, C_SEL);
    if (k == focus) dt_rect(0, y, 3, SCAN_ROW_H, C_ACCENT);
    bool have = k < scan_at;
    dt_text(8, y + 2, &dt_font_bold, C_FG, DT_LEFT, band_table[scan_band[k]].name);
    if (!(have && scan_nocal[k])) dt_rect(56, y + 8, 64, 6, C_KEY);
    if (!have) {
      dt_text(DT_W - 8, y + 3, &dt_font_small, k == scan_at ? C_ACCENT : C_DIM, DT_RIGHT,
              k == scan_at ? "sweeping" DT_S_ELLIPSIS : DT_S_ENDASH);
      continue;
    }
    float w = scan_swr[k];
    dt_color_t c = w <= 1.5f ? C_GOOD : w <= 2.0f ? C_OK : C_HIGH;
    float fill = 1.0f - ((w > 3.0f ? 3.0f : w) - 1.0f) / 2.0f;     // full at 1, short at 3 and over
    if (scan_nocal[k]) dt_text(56, y + 3, &dt_font_small, C_OK, DT_LEFT, "no cal");   // in words, not a bar
    else dt_rect(56, y + 8, 4 + (int)(60 * fill), 6, c);
    if (w > 10.0f) plot_printf(s, sizeof s, ">10");
    else plot_printf(s, sizeof s, "%.1f", w);
    dt_text(126, y + 2, &dt_font_bold, c, DT_LEFT, dt_strdup(s));
    fmt_mhz(s, sizeof s, scan_freq[k]);
    char *m = s; while (*m && *m != ' ') m++; *m = 0;               // without " MHz"
    dt_text(DT_W - 8, y + 3, &dt_font_small, C_DIM, DT_RIGHT, dt_strdup(s));
  }
  if (scan_at < scan_n) soft_key(0, DT_W, "STOP", false, focus == scan_n);
  else {
    soft_key(0, 119, "CAL HF BANDS", false, focus == scan_n);
    soft_key(121, DT_W - 121, "SCAN AGAIN", true, focus == scan_n + 1);
  }
}

static void scan_open_band(int k) {
  scan_stop();
  scan_sweep_band(k);
  have_sweep = false;
  marker = -1;
  go(SCR_MAIN, 0);
}

// A key: STOP while it runs; then CAL HF BANDS (k 0) or SCAN AGAIN (k 1)
static void scan_key(int k) {
  if (scan_at < scan_n) { scan_stop(); request_to_redraw(REDRAW_CLRSCR); }
  else if (k == 0) open_pass(BAND_HF, SCR_SCAN, scan_n);
  else { scan_ret_f0 = getFrequency(0); scan_ret_f1 = getFrequency(sweep_points - 1); scan_begin(); }
}

static void scan_input(const ui_event_t *e) {
  switch (e->type) {
    case UI_EV_STEP: focus = list_step(focus, e, scan_n + (scan_at < scan_n ? 1 : 2)); break;
    case UI_EV_PUSH:
      if (focus >= scan_n) scan_key(focus - scan_n);
      else if (focus < scan_at || scan_at == scan_n) scan_open_band(focus);
      return;
    case UI_EV_HOLD: scan_stop(); go(SCR_MENU, MENU_SCAN); return;
    case UI_EV_TAP:
      if (title_back_hit(e)) { scan_stop(); go(SCR_MENU, MENU_SCAN); return; }
      if (e->y >= KEYS_Y) { scan_key(e->x < 120 ? 0 : 1); return; }
      if (e->y >= SCAN_Y && e->y < SCAN_Y + scan_n * SCAN_ROW_H) {
        int k = (e->y - SCAN_Y) / SCAN_ROW_H;
        if (k < scan_at) scan_open_band(k);
      }
      return;
    default: return;
  }
  request_to_redraw(REDRAW_CLRSCR);
}

// Before a scan with HF bands that have no calibration to use: say which,
// and offer the All HF one (it covers them all; bands with their own keep it)
static void scan_prompt_build(void) {
  char s[96];
  dt_gfx_begin(C_BG);
  title_bar("All-HF scan");
  if (scan_n_bare > 3)                               // many: count them
    plot_printf(s, sizeof s, "%d of %d HF bands have no calibration.", scan_n_bare, scan_n);
  else {                                             // a few: name them
    int n = 0;
    for (int k = 0; k < scan_n_bare; k++)
      n += plot_printf(s + n, sizeof s - n, "%s%s", k ? ", " : "", band_table[scan_bare[k]].name);
    plot_printf(s + n, sizeof s - n, scan_n_bare == 1 ? " has no calibration." : " have no calibration.");
  }
  int y = text_wrap(14, 48, DT_W - 28, &dt_font_head, C_OK, 22, dt_strdup(s));
  y = text_wrap(14, y + 12, DT_W - 28, &dt_font_body, C_FG, 18,
                "CALIBRATE does every HF band in one pass: OPEN, SHORT and LOAD once each.");
  text_wrap(14, y + 12, DT_W - 28, &dt_font_small, C_DIM, 15, "Or scan anyway: those bands read roughly.");
  soft_key(0, 119, "SCAN ANYWAY", false, focus == 0);
  soft_key(121, DT_W - 121, "CALIBRATE", true, focus == 1);
}

static void scan_prompt_input(const ui_event_t *e) {
  switch (e->type) {
    case UI_EV_STEP: focus = list_step(focus, e, 2); break;
    case UI_EV_PUSH: if (focus == 0) scan_begin(); else open_pass(BAND_HF, SCR_SCAN_PROMPT, 1); return;
    case UI_EV_HOLD: go(SCR_MENU, MENU_SCAN); return;
    case UI_EV_TAP:
      if (title_back_hit(e)) { go(SCR_MENU, MENU_SCAN); return; }
      if (e->y >= KEYS_Y) { if (e->x < 120) scan_begin(); else open_pass(BAND_HF, SCR_SCAN_PROMPT, 1); }
      return;
    default: return;
  }
  request_to_redraw(REDRAW_CLRSCR);
}

//*******************************************************************************
// Settings (#18): a tap or a jog push changes the row, saved straight away.
// Touch calibration and About are the only pages under it.
//*******************************************************************************
#if !defined(DIPPER_SIM) && !defined(__FLIP_DISPLAY__)
#error "Settings > Screen needs __FLIP_DISPLAY__ (nanovna.h)"
#endif
enum { SET_THEME, SET_Z0, SET_SWR, SET_CHIP, SET_JOG, SET_SCREEN, SET_TOUCH, SET_ABOUT, SET_ROWS };
#define SET_ROW_H ((DT_H - TITLE_H) / SET_ROWS)   // 36 px for eight: a heading and a note
static const char *const set_label[SET_ROWS] = {"Theme", "Impedance", "SWR screen", "Generator chip", "Jog direction",
                                                "Screen", "Touch calibration", "About"};
static const char *const set_note[SET_ROWS]  = {"for the light you are in", "reference for SWR and return loss",
                                                "Compact: a taller chart, no details", "the chip on this board", "which way lists and the marker move",
                                                "Flipped: for a screen fitted upside down", "two targets, then back here", "version and credits"};
static const char *const gen_name[3] = {"Si5351", "MS5351", "SWC5351"};

static const char *set_value(int r) {
  switch (r) {
    case SET_THEME:  return theme_name[UI_THEME() < 3 ? UI_THEME() : 0];
    case SET_Z0:     return UI_Z0_75() ? "75 " DT_S_OHM : "50 " DT_S_OHM;
    case SET_SWR:    return UI_COMPACT() ? "Compact" : "Full";
    case SET_CHIP:   return gen_name[config._band_mode < 3 ? config._band_mode : 0];
    case SET_JOG:    return VNA_MODE(VNA_MODE_JOG_REVERSE) ? "Up: next" : "Up: previous";
    case SET_SCREEN: return VNA_MODE(VNA_MODE_FLIP_DISPLAY) ? "Flipped" : "Normal";
    default:         return DT_S_RSAQUO;
  }
}

static void settings_build(void) {
  dt_gfx_begin(C_BG);
  title_bar("Settings");
  for (int r = 0; r < SET_ROWS; r++) {
    int y = TITLE_H + r * SET_ROW_H;
    if (r == focus) { dt_rect(0, y, DT_W, SET_ROW_H, C_SEL); dt_rect(0, y, 3, SET_ROW_H, C_ACCENT); }
    dt_text(14, y + 1, &dt_font_head, C_FG, DT_LEFT, set_label[r]);
    dt_text(14, y + 20, &dt_font_small, C_DIM, DT_LEFT, set_note[r]);
    dt_text(DT_W - 12, y + 4, &dt_font_bold, C_ACCENT, DT_RIGHT, set_value(r));
    dt_hline(0, y + SET_ROW_H - 1, DT_W, 1, C_PANEL);
  }
}

static void settings_change(int r) {
  switch (r) {
    case SET_THEME:  config._ui_flags = (config._ui_flags & ~3) | ((UI_THEME() + 1) % 3); break;
    case SET_Z0:     config._ui_flags ^= 4; break;
    case SET_SWR:    config._ui_flags ^= 8; break;
    case SET_CHIP:   open_chip(SCR_SETTINGS); return;  // the chip page, with its check
    case SET_JOG:    config._vna_mode ^= 1 << VNA_MODE_JOG_REVERSE; break;
    // Turned over at the next frame: ui_draw() sets the rotation from this
    // flag, and touch and the jog read it as they go. The touch calibration
    // holds for both.
    case SET_SCREEN: config._vna_mode ^= 1 << VNA_MODE_FLIP_DISPLAY; break;
    case SET_TOUCH:                                    // its own screens, then back here
      if (ui_touch_cal_exec()) break;
      request_to_redraw(REDRAW_CLRSCR);                // skipped: nothing to save
      return;
    case SET_ABOUT:  go(SCR_ABOUT, 0); return;
  }
  config_save();
  request_to_redraw(REDRAW_CLRSCR);
}

static void settings_input(const ui_event_t *e) {
  switch (e->type) {
    case UI_EV_STEP: focus = list_step(focus, e, SET_ROWS); break;
    case UI_EV_PUSH: settings_change(focus); return;
    case UI_EV_HOLD: go(SCR_MENU, MENU_SETTINGS); return;
    case UI_EV_TAP:
      if (title_back_hit(e)) { go(SCR_MENU, MENU_SETTINGS); return; }
      if (e->y >= TITLE_H && e->y < TITLE_H + SET_ROWS * SET_ROW_H) {
        focus = (e->y - TITLE_H) / SET_ROW_H;
        settings_change(focus);
      }
      return;
    default: return;
  }
  request_to_redraw(REDRAW_CLRSCR);
}

// Text wrapped to width w from x, a line every lh pixels; returns the next y.
// Draws pieces of s itself, so s must stay put (a literal).
static int text_wrap(int x, int y, int w, const dt_font_t *f, dt_color_t c, int lh, const char *s) {
  while (*s) {
    int n = 0, fit = 0;
    for (;;) {                                         // the longest run of whole words that fits
      int m = n;
      while (s[m] == ' ') m++;
      while (s[m] && s[m] != ' ' && s[m] != '\n') m++;
      if (fit && dt_text_width_n(f, s, m) > w) break;
      fit = m; n = m;
      if (!s[m] || s[m] == '\n') break;
    }
    dt_text_n(x, y, f, c, DT_LEFT, s, fit);
    y += lh;
    s += fit;
    if (*s == '\n') { s++; if (*s == '\n') { s++; y += lh / 2; } }
    while (*s == ' ') s++;
  }
  return y;
}

static void about_build(void) {
  dt_gfx_begin(C_BG);
  title_bar("About");
  dt_text(12, 42, &dt_font_head, C_FG, DT_LEFT, "Dipper " DIPPER_VERSION);
  dt_text(12, 66, &dt_font_small, C_DIM, DT_LEFT, "Build " DIPPER_BUILD);
  int y = text_wrap(12, 86, DT_W - 24, &dt_font_body, C_DIM, 17, "SWR analyzer for the 2.8\" NanoVNA-H.");
  y = text_wrap(12, y + 10, DT_W - 24, &dt_font_body, C_FG, 17,
                "Built on NanoVNA-D by DiSlord, based on the original NanoVNA by edy555. "
                "Screens after DipStick by HamRadioDude (Dude Tested).\n\n"
                "Atkinson Hyperlegible typeface by the Braille Institute, SIL Open Font License.\n\n"
                "GPL v3 or later.");
  text_wrap(12, y + 10, DT_W - 24, &dt_font_small, C_ACCENT, 15, "github.com/jiannazzone/Dipper");
}

static void about_input(const ui_event_t *e) {
  if (e->type == UI_EV_PUSH || e->type == UI_EV_HOLD || (e->type == UI_EV_TAP && title_back_hit(e)))
    go(SCR_SETTINGS, SET_ABOUT);
}

//*******************************************************************************
// First boot (#20): no saved config. Touch calibration (skippable with the
// jog), a check target, then the generator chip; saved, then the menu.
//*******************************************************************************
#define CHECK_X  120                     // the check target
#define CHECK_Y  200
#define CHECK_OK  20                     // a tap this close (pixels) is right
static int touch_target = -1;            // touch calibration's target on show, -1 none
static int check_miss = -1;              // pixels the check tap missed by, -1 not tapped yet

void screen_touch_target(int n) { touch_target = n; }

static void crosshair(int x, int y, dt_color_t c) {
  dt_hline(x - 12, y, 25, 1, c);
  dt_vline(x, y - 12, 25, 1, c);
  dt_circle(x * 16, y * 16, 8 * 16, 2, c);
}

// Touch calibration's targets (ui.c drives it)
static void touch_target_build(void) {
  dt_gfx_begin(C_BG);
  int x = touch_target == 0 ? DT_W - 1 - TOUCH_CAL_OFFSET : TOUCH_CAL_OFFSET;
  int y = touch_target == 0 ? TOUCH_CAL_OFFSET : DT_H - 1 - TOUCH_CAL_OFFSET;
  crosshair(x, y, C_ACCENT);
  dt_text(DT_W / 2, 120, &dt_font_head, C_FG, DT_CENTER, "Tap the target");
  dt_text(DT_W / 2, 144, &dt_font_small, C_DIM, DT_CENTER, touch_target == 0 ? "1 of 2, top right" : "2 of 2, bottom left");
  dt_text(DT_W / 2, 180, &dt_font_small, C_DIM, DT_CENTER, "Push the jog to skip");
}

static void welcome_build(void) {
  dt_gfx_begin(C_BG);
  title_plain("Welcome to Dipper");
  int y = text_wrap(14, 56, DT_W - 28, &dt_font_body, C_FG, 18,
                    "First, line up the touch screen: tap two targets as they appear, then one more to check.");
  y = text_wrap(14, y + 16, DT_W - 28, &dt_font_head, C_ACCENT, 22, "Tap anywhere to start.");
  text_wrap(14, y + 10, DT_W - 28, &dt_font_small, C_DIM, 15, "Push the jog to skip it and keep the screen's default.");
}

static void run_touch_cal(void) {
  check_miss = -1;
  if (ui_touch_cal_exec()) { config_save(); go(SCR_TOUCH_CHECK, 0); }
  else open_chip(SCR_WELCOME);
}

static void welcome_input(const ui_event_t *e) {
  if (e->type == UI_EV_TAP) run_touch_cal();
  else if (e->type == UI_EV_PUSH) open_chip(SCR_WELCOME);
}

static void touch_check_build(void) {
  char s[48];
  dt_gfx_begin(C_BG);
  title_plain("Check the touch screen");
  crosshair(CHECK_X, CHECK_Y, C_ACCENT);
  if (check_miss < 0) {
    dt_text(DT_W / 2, 60, &dt_font_head, C_FG, DT_CENTER, "Tap the target");
    dt_text(DT_W / 2, 86, &dt_font_small, C_DIM, DT_CENTER, "Push the jog to keep it as it is");
  } else {
    plot_printf(s, sizeof s, "That was %d px off", check_miss);
    dt_text(DT_W / 2, 52, &dt_font_head, C_OK, DT_CENTER, dt_strdup(s));
    dt_text(DT_W / 2, 78, &dt_font_body, C_FG, DT_CENTER, "Tap anywhere to line it up again,");
    dt_text(DT_W / 2, 96, &dt_font_body, C_FG, DT_CENTER, "or push the jog to keep it.");
  }
}

static void touch_check_input(const ui_event_t *e) {
  if (e->type == UI_EV_PUSH) { open_chip(SCR_WELCOME); return; }
  if (e->type != UI_EV_TAP) return;
  if (check_miss >= 0) { run_touch_cal(); return; }  // missed: calibrate again
  int dx = e->x - CHECK_X, dy = e->y - CHECK_Y, d2 = dx * dx + dy * dy;
  if (d2 <= CHECK_OK * CHECK_OK) { open_chip(SCR_WELCOME); return; }
  int d = 0;
  while ((d + 1) * (d + 1) <= d2) d++;               // whole pixels
  check_miss = d;
  request_to_redraw(REDRAW_CLRSCR);
}

// Generator chip: pick it, or let the check find it. The registers can't tell
// the chips apart yet (#11); the reference level can (generator_test()).
#define CHIP_Y     104
#define CHIP_ROW_H  44                  // rows at least 44 px (doc/ui-plan.md)
#define CHIP_CHECK   3                  // focus on the CHECK FOR ME key
static uint8_t chip_from = SCR_WELCOME;  // first boot, or Settings
static int8_t  gen_db[3][GEN_TEST_POINTS];
static int     gen_best = -1;            // the check's verdict, -1 can't tell
static int     gen_drops[3], gen_level[3];

static void open_chip(uint8_t from) {
  chip_from = from;
  go(SCR_CHIP, from == SCR_WELCOME ? CHIP_CHECK : config._band_mode);
}

static void chip_build(void) {
  dt_gfx_begin(C_BG);
  if (chip_from == SCR_WELCOME) title_plain("Generator chip"); else title_bar("Generator chip");
  int y = text_wrap(14, 42, DT_W - 28, &dt_font_body, C_FG, 17, "Which oscillator chip is in this H?");
  text_wrap(14, y + 4, DT_W - 28, &dt_font_small, C_DIM, 15,
            "Not sure? CHECK FOR ME tries each one.");
  for (int r = 0; r < 3; r++) {
    int ry = CHIP_Y + r * CHIP_ROW_H;
    if (r == focus) { dt_rect(0, ry, DT_W, CHIP_ROW_H, C_SEL); dt_rect(0, ry, 3, CHIP_ROW_H, C_ACCENT); }
    dt_text(14, ry + 11, &dt_font_head, C_FG, DT_LEFT, gen_name[r]);
    if (r == config._band_mode && chip_from != SCR_WELCOME)
      dt_text(DT_W - 12, ry + 14, &dt_font_small, C_ACCENT, DT_RIGHT, "in use");
    dt_hline(0, ry + CHIP_ROW_H - 1, DT_W, 1, C_PANEL);
  }
  soft_key(0, DT_W, focus < 0 ? "CHECKING" DT_S_ELLIPSIS : "CHECK FOR ME", true, focus == CHIP_CHECK);
}

static void chip_choose(int r) {
  config._band_mode = r;
  si5351_set_band_mode(r);
  config_save();
  if (chip_from == SCR_WELCOME) go(SCR_FIRST_CAL, 1);   // first boot: then the offer to calibrate
  else go(SCR_SETTINGS, SET_CHIP);
}

// The check: each setting's reference level; the right one has no dropouts
static void chip_check(void) {
  focus = -1;                                        // "Checking..." on the key
  ui_draw_now();
  generator_test(gen_db);
  for (int m = 0; m < 3; m++) {
    // Its usual level: the upper quartile, so it holds even when a plan
    // fails over half the range; a dropout is a point 12 dB under it
    int lo = -128, hi = 127;
    while (lo < hi) {                                // the smallest level with 3/4 of the points at or below it
      int mid = lo + (hi - lo) / 2, c = 0;
      for (int i = 0; i < GEN_TEST_POINTS; i++) c += gen_db[m][i] <= mid;
      if (c * 4 >= 3 * GEN_TEST_POINTS) hi = mid; else lo = mid + 1;
    }
    gen_level[m] = lo;
    gen_drops[m] = 0;
    for (int i = 0; i < GEN_TEST_POINTS; i++) gen_drops[m] += gen_db[m][i] < lo - 12;
  }
  // The most demanding plan the chip runs cleanly: a chip that can do the
  // SWC5351's (fastest PLL) can do the MS5351's, which asks more than the Si5351's
  static const uint8_t demanding[3] = {2, 1, 0};
  gen_best = -1;
  for (int k = 0; k < 3 && gen_best < 0; k++)
    if (gen_drops[demanding[k]] <= 1) gen_best = demanding[k];
  go(SCR_GEN_CHECK, 0);
}

static void chip_input(const ui_event_t *e) {
  switch (e->type) {
    case UI_EV_STEP: focus = list_step(focus, e, 4); break;
    case UI_EV_PUSH: if (focus == CHIP_CHECK) chip_check(); else chip_choose(focus); return;
    case UI_EV_HOLD: if (chip_from != SCR_WELCOME) go(SCR_SETTINGS, SET_CHIP); return;
    case UI_EV_TAP:
      if (chip_from != SCR_WELCOME && title_back_hit(e)) { go(SCR_SETTINGS, SET_CHIP); return; }
      if (e->y >= KEYS_Y) { chip_check(); return; }
      if (e->y >= CHIP_Y && e->y < CHIP_Y + 3 * CHIP_ROW_H) chip_choose((e->y - CHIP_Y) / CHIP_ROW_H);
      return;
    default: return;
  }
  request_to_redraw(REDRAW_CLRSCR);
}

// The check's result: each setting's level across 50-900 MHz, and the verdict
static void gen_check_build(void) {
  char s[40];
  dt_gfx_begin(C_BG);
  title_bar("Generator check");
  int top = -127;
  for (int m = 0; m < 3; m++) for (int i = 0; i < GEN_TEST_POINTS; i++) if (gen_db[m][i] > top) top = gen_db[m][i];
  for (int m = 0; m < 3; m++) {
    int y0 = 36 + m * 60, cy = y0 + 16, ch = 40;
    dt_text(10, y0, &dt_font_bold, m == gen_best ? C_GOOD : C_FG, DT_LEFT, gen_name[m]);
    plot_printf(s, sizeof s, gen_drops[m] == 1 ? "1 dropout" : "%d dropouts", gen_drops[m]);
    dt_text(DT_W - 10, y0 + 1, &dt_font_small, gen_drops[m] ? C_HIGH : C_DIM, DT_RIGHT, dt_strdup(s));
    dt_hline(8, cy + ch, 224, 1, C_GRID);
    int n = (GEN_TEST_POINTS + 1) / 2;               // every other point
    int16_t *xy = dt_points(n);
    if (!xy) continue;
    for (int k = 0; k < n; k++) {
      int i = 2 * k, d = top - gen_db[m][i];         // dB below the strongest
      if (d > 40) d = 40;
      xy[2 * k] = 8 + i * 223 / (GEN_TEST_POINTS - 1);
      xy[2 * k + 1] = cy + d * ch / 40;
    }
    dt_polyline(xy, n, 1, m == gen_best ? C_GOOD : C_ACCENT);
  }
  dt_text(8, 214, &dt_font_tiny, C_DIM, DT_LEFT, "50");
  dt_text(DT_W / 2, 214, &dt_font_tiny, C_DIM, DT_CENTER, "MHz");
  dt_text(232, 214, &dt_font_tiny, C_DIM, DT_RIGHT, "900");
  if (gen_best >= 0) {                               // which settings run, not which chip it is
    plot_printf(s, sizeof s, "Runs cleanly with %s", gen_name[gen_best]);
    dt_text(10, 232, &dt_font_head, C_FG, DT_LEFT, dt_strdup(s));
    if (gen_best != 0)                               // past an Si5351's rating, if that is what it is
      dt_text(10, 254, &dt_font_small, C_DIM, DT_LEFT, "Odd readings when hot or cold? Try Si5351.");
    plot_printf(s, sizeof s, "USE %s", gen_name[gen_best]);
    soft_key(0, DT_W, dt_strdup(s), true, false);
  } else {
    dt_text(10, 232, &dt_font_head, C_OK, DT_LEFT, "No setting runs cleanly");
    soft_key(0, DT_W, "PICK ONE", false, false);
  }
}

static void gen_check_input(const ui_event_t *e) {
  bool use = gen_best >= 0 && (e->type == UI_EV_PUSH || (e->type == UI_EV_TAP && e->y >= KEYS_Y));
  if (use) { chip_choose(gen_best); return; }
  if (e->type == UI_EV_PUSH || e->type == UI_EV_HOLD || (e->type == UI_EV_TAP && (e->y >= KEYS_Y || title_back_hit(e))))
    go(SCR_CHIP, gen_best >= 0 ? gen_best : CHIP_CHECK);
}

// First boot's last page: nothing is calibrated yet, so offer every band in
// one pass (Calibrate, #43); later, it is in the menu
static void first_cal_build(void) {
  dt_gfx_begin(C_BG);
  title_plain("Calibrate");
  int y = text_wrap(14, 48, DT_W - 28, &dt_font_head, C_FG, 22, "Readings need a calibration to be right.");
  y = text_wrap(14, y + 12, DT_W - 28, &dt_font_body, C_FG, 18,
                "With your OPEN, SHORT and LOAD, Dipper can do every band now: three swaps, a few minutes.");
  text_wrap(14, y + 12, DT_W - 28, &dt_font_small, C_DIM, 15, "Or later: Menu, Calibrate.");
  soft_key(0, 119, "LATER", false, focus == 0);
  soft_key(121, DT_W - 121, "CALIBRATE ALL", true, focus == 1);
}

static void first_cal_choose(int k) {
  if (k == 0) go(SCR_MENU, MENU_BAND);
  else open_pass(-1, SCR_MENU, MENU_BAND);         // every band; done or back: the menu
}

static void first_cal_input(const ui_event_t *e) {
  switch (e->type) {
    case UI_EV_STEP: focus = list_step(focus, e, 2); break;
    case UI_EV_PUSH: first_cal_choose(focus); return;
    case UI_EV_TAP:  if (e->y >= KEYS_Y) first_cal_choose(e->x < 120 ? 0 : 1); return;
    default: return;
  }
  request_to_redraw(REDRAW_CLRSCR);
}

void screen_init(bool first_boot) {
  if (first_boot) go(SCR_WELCOME, 0);
  else go(SCR_MENU, MENU_BAND);
}

//*******************************************************************************
// Tune (#28): one frequency, live, for adjusting a tuner, a whip or a matching
// network. Menu, Tune picks a band first; Tune starts at the band's dip and
// stays inside its sweep, so its calibration holds. Back: the picker.
//*******************************************************************************
#define TUNE_POINTS 11                   // measured at the one frequency, averaged
static const uint32_t tune_steps[3] = {1000, 10000, 100000};
static freq_t  tune_f, tune_lo, tune_hi; // the frequency, and the sweep it may move within
static uint16_t tune_points_was;         // the sweep's points, for when Tune closes
static int     tune_step = 1;            // index into tune_steps
static bool    tune_have;                // a reading at tune_f is in
static float   tune_gr, tune_gi;         // its S11 (as measured, 50 ohm), averaged
static float   tune_best = 999.0f;       // the lowest SWR since Tune opened, and where
static freq_t  tune_best_f;
static freq_t  tune_reading_f;           // the frequency the reading on show was taken at
static const band_t *tune_band;
static bool    tune_finding;             // sweeping the band once, for its dip

// Tune on band b: sweep it once (its calibration loaded), then start at its
// dip, the best match, a few kHz from where the adjusting happens
static void tune_open_band(const band_t *b) {
  uint32_t a, z;
  band_sweep(b, &a, &z);
  select_range(a, z);
  tune_band = b; tune_lo = a; tune_hi = z;
  tune_finding = true; tune_have = false; tune_best = 999.0f; tune_step = 1;
  have_sweep = false;
  go(SCR_TUNE, 0);
}

static void tune_close(void) {                      // the band's own sweep back, and the picker
  if (!tune_finding) {
    set_cw(tune_lo, tune_points_was);               // its points first: select_range keeps them
    select_range(tune_lo, tune_hi);                 // if no calibration slot brings its own
  }
  have_sweep = false;
  go(SCR_BANDS, -1);                                // the band highlighted
}

// Move by steps of the step, landing on its multiples: from 14.119 with
// 100 kHz, up is 14.200 and down 14.100 (changing the step doesn't move it)
static void tune_move(int dir, int steps) {
  int64_t st = tune_steps[tune_step], f;
  if (dir > 0) f = ((int64_t)tune_f / st + steps) * st;
  else         f = (((int64_t)tune_f + st - 1) / st - steps) * st;
  if (f < tune_lo) f = tune_lo;
  if (f > tune_hi) f = tune_hi;
  if ((freq_t)f == tune_f) return;
  tune_f = (freq_t)f;
  set_cw(tune_f, TUNE_POINTS);
}

// A sweep is in: the band's, for its dip; then each at tune_f, averaged,
// keeping the best
static void tune_sweep_done(void) {
  int n = sweep_points;
  if (tune_finding) {
    int d = lowest_swr(n, NULL);
    tune_f = (getFrequency(d) + 500) / 1000 * 1000;  // whole kHz
    if (tune_f < tune_lo) tune_f = tune_lo;
    if (tune_f > tune_hi) tune_f = tune_hi;
    tune_points_was = n;
    tune_finding = false;
    set_cw(tune_f, TUNE_POINTS);
    return;
  }
  float re = 0, im = 0;
  for (int i = 0; i < n; i++) { re += measured[0][i][0]; im += measured[0][i][1]; }
  tune_gr = re / n; tune_gi = im / n;
  tune_have = true;
  tune_reading_f = getFrequency(0);
  float w = 0;
  for (int i = 0; i < n; i++) w += swr_at(i);       // its SWR, at the reference impedance in Settings
  w /= n;
  if (w < tune_best) { tune_best = w; tune_best_f = tune_f; }
}

// Tune's frequencies: always to the kHz, its smallest step ("146.120 MHz")
static void fmt_mhz_khz(char *s, int len, uint32_t f) { plot_printf(s, len, "%.3f MHz", f / 1e6f); }

static int tune_meter_x(float swr) {                // the meter: 1 at the left, 3 and over at the right
  if (swr > 3.0f) swr = 3.0f;
  return 20 + (int)((swr - 1.0f) / 2.0f * 200.0f + 0.5f);
}

static void tune_build(void) {
  char s[48], a[24];
  dt_gfx_begin(C_BG);
  plot_printf(s, sizeof s, "Tune: %s", tune_band->name);
  title_bar(dt_strdup(s));
  if (tune_finding) {
    dt_text(12, 60, &dt_font_head, C_FG, DT_LEFT, "Finding the dip" DT_S_ELLIPSIS);
    dt_text(12, 86, &dt_font_small, C_DIM, DT_LEFT, "Tune starts at the best match in the band.");
    return;
  }

  // Frequency, step, calibration
  fmt_mhz_khz(a, sizeof a, tune_f);
  dt_text(12, 38, &dt_font_title, C_FG, DT_LEFT, dt_strdup(a));
  plot_printf(s, sizeof s, "step %d kHz", (int)(tune_steps[tune_step] / 1000));
  dt_text(12, 66, &dt_font_small, C_DIM, DT_LEFT, dt_strdup(s));
  if (!(cal_status & CALSTAT_APPLY)) {
    dt_rect(DT_W - 60, 44, 48, 15, C_OK);
    dt_text(DT_W - 36, 43, &dt_font_small, C_BG, DT_CENTER, "NO CAL");
  } else if (cal_frequency0 != tune_lo || cal_frequency1 != tune_hi)
    dt_text(DT_W - 12, 43, &dt_font_small, C_OK, DT_RIGHT, "CAL ~");
  else
    dt_text(DT_W - 12, 43, &dt_font_small, C_GOOD, DT_RIGHT, "CAL OK");

  if (!tune_have) {
    dt_text(12, 100, &dt_font_head, C_FG, DT_LEFT, "Measuring" DT_S_ELLIPSIS);
  } else {
    // The reading, dimmed while it is still the last frequency's (just after a step)
    bool fresh = tune_reading_f == tune_f;
    dt_color_t vc = fresh ? C_FG : C_DIM;
    // SWR, at the reference impedance in Settings
    float w = 0;
    for (int i = 0; i < sweep_points; i++) w += swr_at(i);
    w /= sweep_points;
    if (w > 10.0f) dt_text(8, 80, &dt_font_huge, vc, DT_LEFT, ">10");
    else { plot_printf(s, sizeof s, "%.2f", w); dt_text(8, 80, &dt_font_huge, vc, DT_LEFT, dt_strdup(s)); }
    const char *word = w <= 1.5f ? "GOOD" : w <= 2.0f ? "OK" : w <= 3.0f ? "HIGH" : "VERY HIGH";
    dt_color_t qc = !fresh ? C_DIM : w <= 1.5f ? C_GOOD : w <= 2.0f ? C_OK : C_HIGH;
    dt_text(DT_W - 12, 98, &dt_font_head, qc, DT_RIGHT, word);

    // Meter: now, and the best since Tune opened
    dt_rect(20, 148, 200, 8, C_KEY);
    dt_rect(20, 148, tune_meter_x(w) - 20 > 2 ? tune_meter_x(w) - 20 : 2, 8, qc);
    dt_vline(tune_meter_x(tune_best), 143, 18, 2, C_FG);
    dt_text(20, 127, &dt_font_small, C_DIM, DT_CENTER, "1");
    dt_text(220, 127, &dt_font_small, C_DIM, DT_CENTER, "3+");
    fmt_mhz_khz(a, sizeof a, tune_best_f);
    if (tune_best > 10.0f) plot_printf(s, sizeof s, "best >10 at %s", a);
    else plot_printf(s, sizeof s, "best %.2f at %s", tune_best, a);
    dt_text(DT_W / 2, 163, &dt_font_small, C_DIM, DT_CENTER, dt_strdup(s));

    // Details: R + jX, |Z|, series L or C, return loss
    float gr = tune_gr, gi = tune_gi, den = (1.0f - gr) * (1.0f - gr) + gi * gi;
    float R = den > 1e-6f ? Z0 * (1.0f - gr * gr - gi * gi) / den : 1e6f;
    float X = den > 1e-6f ? Z0 * 2.0f * gi / den : 0.0f;
    static const char *const label[4] = {"R + jX", "|Z|", NULL, "Return loss"};
    const char *lc = X > 0.5f ? "Series L" : X < -0.5f ? "Series C" : "Reactance";
    for (int r = 0; r < 4; r++) dt_text(12, 186 + r * 20, &dt_font_body, C_DIM, DT_LEFT, label[r] ? label[r] : lc);
    if (R > 9999.0f || R < -9999.0f || X > 9999.0f || X < -9999.0f) plot_printf(s, sizeof s, "over 9999 " DT_S_OHM);
    else plot_printf(s, sizeof s, "%.1f %s j%.1f " DT_S_OHM, R, X < 0 ? DT_S_MINUS : "+", X < 0 ? -X : X);
    dt_text(DT_W - 12, 186, &dt_font_body, vc, DT_RIGHT, dt_strdup(s));
    float z = vna_sqrtf(R * R + X * X);
    if (z > 9999.0f) plot_printf(s, sizeof s, "over 9999 " DT_S_OHM); else plot_printf(s, sizeof s, "%.1f " DT_S_OHM, z);
    dt_text(DT_W - 12, 206, &dt_font_body, vc, DT_RIGHT, dt_strdup(s));
    float wr = 2.0f * 3.14159265f * (float)tune_f;
    if (X > 0.5f) plot_printf(s, sizeof s, "%.3f " DT_S_MICRO "H", X / wr * 1e6f);
    else if (X < -0.5f) plot_printf(s, sizeof s, "%.1f pF", 1e12f / (wr * -X));
    else plot_printf(s, sizeof s, "none (X under 0.5 " DT_S_OHM ")");
    dt_text(DT_W - 12, 226, &dt_font_body, vc, DT_RIGHT, dt_strdup(s));
    float g2 = 0;
    { float r2, i2; for (int i = 0; i < sweep_points; i++) { gamma_at(i, &r2, &i2); g2 += r2 * r2 + i2 * i2; } g2 /= sweep_points; }
    if (g2 < 1e-6f) plot_printf(s, sizeof s, "over 60 dB"); else plot_printf(s, sizeof s, "%.1f dB", -vna_log10f_x_10(g2));
    dt_text(DT_W - 12, 246, &dt_font_body, vc, DT_RIGHT, dt_strdup(s));
  }

  // Keys: - STEP +
  static const char *const key[3] = {DT_S_MINUS, "STEP", "+"};
  for (int k = 0; k < 3; k++) {
    int kx = k * 81, kw = k == 2 ? DT_W - kx : 79;
    dt_rect(kx, KEYS_Y, kw, KEYS_H, C_KEY);
    dt_text(kx + kw / 2, KEYS_Y + (k == 1 ? 13 : 9), k == 1 ? &dt_font_bold : &dt_font_head, C_FG, DT_CENTER, key[k]);
  }
}

static void tune_input(const ui_event_t *e) {
  if (tune_finding && e->type != UI_EV_HOLD && !(e->type == UI_EV_TAP && title_back_hit(e))) return;
  switch (e->type) {
    case UI_EV_STEP: tune_move(e->dir, e->steps); break;
    case UI_EV_PUSH: tune_step = (tune_step + 1) % 3; break;
    case UI_EV_HOLD: tune_close(); return;
    case UI_EV_TAP:
      if (title_back_hit(e)) { tune_close(); return; }
      if (e->y < KEYS_Y) return;
      if (e->x < 80) tune_move(-1, 1);
      else if (e->x < 160) tune_step = (tune_step + 1) % 3;
      else tune_move(1, 1);
      break;
    default: return;
  }
  request_to_redraw(REDRAW_CLRSCR);
}

//*******************************************************************************
// Help (#29): a few lines per screen, from the ? on its title bar, and all of
// them from Menu, Help. The main screen has no title bar: its page is in the
// list. Edit the texts here; make sim fails a page that runs off the screen.
//*******************************************************************************
enum { HELP_MAIN, HELP_MENU, HELP_BAND, HELP_CAL, HELP_TUNE, HELP_SCAN, HELP_SETTINGS, HELP_TOPICS };
static const char *const help_title[HELP_TOPICS] = {
  "The SWR screen", "The menu", "Picking a band", "Calibrating", "Tune", "All-HF scan", "Settings"};
static const char *const help_text[HELP_TOPICS] = {
  // HELP_MAIN
  "Big number: SWR at the point of best match\n\n"
  "GOOD to 1.5 " DT_S_MIDDOT " OK to 2 " DT_S_MIDDOT " HIGH to 3\n\n"
  "Jog or tap the chart: move the marker\n\n"
  "Push: marker back to the dip\n\n"
  "Settings, SWR screen, Compact: a taller chart\n\n"
  "BAND: another band " DT_S_MIDDOT " CAL: calibrate it\n\n"
  "Hold or MENU: the menu",
  // HELP_MENU
  "Band: pick a band and see its SWR\n\n"
  "All-HF scan: best SWR on every HF band\n\n"
  "Tune: one frequency, live\n\n"
  "Calibrate: every band, a group, or one\n\n"
  "Hold the jog anywhere else to go back.",
  // HELP_BAND
  "Pick a group, then a band.\n\n"
  "cal: the band has its own calibration\n\n"
  "CAL ~: from a wider calibration\n\n"
  "NO CAL: not calibrated",
  // HELP_CAL
  "Menu, Calibrate: every band or a group in one pass, or one band.\n\n"
  "OPEN, SHORT, LOAD on PORT 1 (right), MEASURE each.\n\n"
  "Each band's is saved and loads with the band.\n\n"
  "Wrong part? Check PORT 1.\n\n"
  "Hold: stop, keep the old calibration.",
  // HELP_TUNE
  "One frequency, live: for a tuner, a whip or a matching network.\n\n"
  "Pick a band; Tune starts at its dip.\n\n"
  "Jog or " DT_S_MINUS " / +: change the frequency\n\n"
  "Push or STEP: 1, 10, 100 kHz steps\n\n"
  "The tick on the meter: the best SWR since Tune opened\n\n"
  "Series L or C: what the antenna's reactance looks like",
  // HELP_SCAN
  "Best SWR on each HF band.\n\n"
  "Tap a band to open it.\n\n"
  "no cal: the band has no calibration\n\n"
  "CAL HF BANDS: every HF band in one pass",
  // HELP_SETTINGS
  "Tap or push a row to change or open it. Saved at once.\n\n"
  "SWR screen: Compact drops the details for a taller chart.\n\n"
  "Generator chip: CHECK FOR ME finds it.\n\n"
  "Screen: Flipped, if it shows upside down.\n\n"
  "Touch calibration: push to skip.",
};

#define HELP_ROW_H ((DT_H - TITLE_H) / HELP_TOPICS)   // 41 px for seven: as close to 44 as they fit
static int help_topic;                   // the page on show
static uint8_t help_from;                // the screen it was opened from, and its focus
static int help_from_focus;

static int help_for(uint8_t scr) {
  switch (scr) {
    case SCR_GROUPS: case SCR_BANDS: return HELP_BAND;
    case SCR_CAL: case SCR_CAL_HUB: case SCR_PASS: return HELP_CAL;
    case SCR_TUNE:                   return HELP_TUNE;
    case SCR_SCAN: case SCR_SCAN_PROMPT: return HELP_SCAN;
    case SCR_SETTINGS:               return HELP_SETTINGS;
    case SCR_CHIP: case SCR_GEN_CHECK:                     // Settings' pages; none at first boot
                                     return chip_from == SCR_WELCOME ? -1 : HELP_SETTINGS;
    default:                         return -1;
  }
}

static void open_help(int topic) {
  help_from = screen; help_from_focus = focus; help_topic = topic;
  go(SCR_HELP, 0);
}

#ifdef DIPPER_SIM
int help_bottom;                         // where the page's text ends (the simulator checks it)
#endif
static void help_build(void) {
  dt_gfx_begin(C_BG);
  title_bar(help_title[help_topic]);
  int y = text_wrap(12, TITLE_H + 12, DT_W - 24, &dt_font_body, C_FG, 18, help_text[help_topic]);
#ifdef DIPPER_SIM
  help_bottom = y;
#endif
  (void)y;
}

static void help_input(const ui_event_t *e) {
  if (e->type == UI_EV_PUSH || e->type == UI_EV_HOLD || (e->type == UI_EV_TAP && title_back_hit(e)))
    go(help_from, help_from_focus);
}

static void help_index_build(void) {
  dt_gfx_begin(C_BG);
  title_bar("Help");
  for (int r = 0; r < HELP_TOPICS; r++) {
    int y = TITLE_H + r * HELP_ROW_H;
    if (r == focus) { dt_rect(0, y, DT_W, HELP_ROW_H, C_SEL); dt_rect(0, y, 3, HELP_ROW_H, C_ACCENT); }
    dt_text(14, y + (HELP_ROW_H - 21) / 2, &dt_font_head, C_FG, DT_LEFT, help_title[r]);
    dt_hline(0, y + HELP_ROW_H - 1, DT_W, 1, C_PANEL);
  }
}

static void help_index_input(const ui_event_t *e) {
  switch (e->type) {
    case UI_EV_STEP: focus = list_step(focus, e, HELP_TOPICS); break;
    case UI_EV_PUSH: open_help(focus); return;
    case UI_EV_HOLD: go(SCR_MENU, MENU_HELP); return;
    case UI_EV_TAP:
      if (title_back_hit(e)) { go(SCR_MENU, MENU_HELP); return; }
      if (e->y >= TITLE_H && e->y < TITLE_H + HELP_TOPICS * HELP_ROW_H) { focus = (e->y - TITLE_H) / HELP_ROW_H; open_help(focus); }
      return;
    default: return;
  }
  request_to_redraw(REDRAW_CLRSCR);
}

//*******************************************************************************
// The screen on show
//*******************************************************************************
// Show screen scr with tile f highlighted (bands: -1 for the band on show)
static void go(uint8_t scr, int f) {
  if (scr == SCR_BANDS && f < 0) {
    const band_t *on = band_of_sweep(getFrequency(0), getFrequency(sweep_points - 1));
    uint8_t idx[16]; int n = bands_in(group, idx, sizeof idx);
    f = 0;
    for (int k = 0; k < n; k++) if (&band_table[idx[k]] == on) f = k;
  }
  screen = scr;
  focus = f;
  request_to_redraw(REDRAW_CLRSCR);
}

void screen_build(void) {
  th = &themes[UI_THEME() < 3 ? UI_THEME() : 0];
  if (touch_target >= 0) { touch_target_build(); return; }
  switch (screen) {
    case SCR_GROUPS: groups_build(); break;
    case SCR_BANDS:  bands_build(); break;
    case SCR_CAL:    cal_build(); break;
    case SCR_CAL_DONE: cal_done_build(); break;
    case SCR_MENU:   menu_build(); break;
    case SCR_SCAN:   scan_build(); break;
    case SCR_SETTINGS: settings_build(); break;
    case SCR_ABOUT:  about_build(); break;
    case SCR_WELCOME: welcome_build(); break;
    case SCR_TOUCH_CHECK: touch_check_build(); break;
    case SCR_CHIP:   chip_build(); break;
    case SCR_GEN_CHECK: gen_check_build(); break;
    case SCR_HELP:   help_build(); break;
    case SCR_HELP_INDEX: help_index_build(); break;
    case SCR_SCAN_PROMPT: scan_prompt_build(); break;
    case SCR_TUNE:   tune_build(); break;
    case SCR_CAL_HUB: cal_hub_build(); break;
    case SCR_PASS:   pass_build(); break;
    case SCR_PASS_DONE: pass_done_build(); break;
    case SCR_FIRST_CAL: first_cal_build(); break;
    default:         main_build(); break;
  }
}
void screen_input(const ui_event_t *e) {
  if (e->type == UI_EV_TAP && title_help_hit(e) && help_for(screen) >= 0) { open_help(help_for(screen)); return; }
  switch (screen) {
    case SCR_GROUPS: groups_input(e); break;
    case SCR_BANDS:  bands_input(e); break;
    case SCR_CAL:    cal_input(e); break;
    case SCR_CAL_DONE: cal_done_input(e); break;
    case SCR_MENU:   menu_input(e); break;
    case SCR_SCAN:   scan_input(e); break;
    case SCR_SETTINGS: settings_input(e); break;
    case SCR_ABOUT:  about_input(e); break;
    case SCR_WELCOME: welcome_input(e); break;
    case SCR_TOUCH_CHECK: touch_check_input(e); break;
    case SCR_CHIP:   chip_input(e); break;
    case SCR_GEN_CHECK: gen_check_input(e); break;
    case SCR_HELP:   help_input(e); break;
    case SCR_HELP_INDEX: help_index_input(e); break;
    case SCR_SCAN_PROMPT: scan_prompt_input(e); break;
    case SCR_TUNE:   tune_input(e); break;
    case SCR_CAL_HUB: cal_hub_input(e); break;
    case SCR_PASS:   pass_input(e); break;
    case SCR_PASS_DONE: pass_done_input(e); break;
    case SCR_FIRST_CAL: first_cal_input(e); break;
    default:         main_input(e); break;
  }
}
// The menu does not redraw on a sweep: redraw it when its battery icon would change
bool screen_battery_changed(void) {
  return screen == SCR_MENU && touch_target < 0 && battery_state() != battery_shown;
}

bool screen_sweep_done(void) {
  have_sweep = true;
  if (screen == SCR_SCAN && scan_at < scan_n) scan_sweep_done();   // asks for its own redraw
  if (screen == SCR_TUNE) tune_sweep_done();
  return screen == SCR_MAIN || screen == SCR_TUNE;
}

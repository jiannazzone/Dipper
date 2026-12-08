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
#endif
#include <string.h>
#include "screens.h"
#include "bands.h"

// Dark theme colours (doc/ui-plan.md; the themes come with Settings, #18)
#define C_BG       DT_RGB(0x0B, 0x0E, 0x12)
#define C_FG       DT_RGB(0xF4, 0xF6, 0xF8)
#define C_DIM      DT_RGB(0x9A, 0xA4, 0xAF)
#define C_PANEL    DT_RGB(0x15, 0x1B, 0x22)
#define C_KEY      DT_RGB(0x1E, 0x26, 0x30)
#define C_ACCENT   DT_RGB(0x46, 0xC8, 0xE8)
#define C_ACCENT_FG DT_RGB(0x04, 0x15, 0x1B)
#define C_GOOD     DT_RGB(0x5B, 0xE3, 0x9A)
#define C_OK       DT_RGB(0xFF, 0xC8, 0x5C)
#define C_HIGH     DT_RGB(0xFF, 0x8A, 0x7A)
#define C_GRID     DT_RGB(0x33, 0x40, 0x4D)
#define C_BAND     DT_RGB(0x13, 0x26, 0x2E)   // the accent at 13 % over the background

#define Z0 50.0f                         // reference impedance (75 ohm later, #18)

// Battery bars, as NanoVNA-D drew them (doc/ui-plan.md, Decisions 5)
#define BATTERY_EMPTY_MV 3200
#define BATTERY_FULL_MV  4100
#define BATTERY_LOW_MV   3300

//*******************************************************************************
// Main SWR screen (#13)
//*******************************************************************************
// Layout, in portrait pixels
#define STATUS_H   24
#define CHART_X     8
#define CHART_Y   186                    // plot area; the frequency labels go below it
#define CHART_W   224
#define CHART_H    72
#define KEYS_Y    276                    // BAND, CAL, MENU
#define KEYS_H     44

enum { SCR_MAIN, SCR_GROUPS, SCR_BANDS };
static uint8_t screen = SCR_MAIN;        // the screen on show
static int  focus;                       // the highlighted tile or row
static int  group;                       // band picker: BAND_HF ...
static void go(uint8_t scr, int f);

static bool have_sweep;                  // measured[] holds a finished sweep
static int  dip;                         // lowest SWR point of the last frame
static int  marker = -1;                 // marker point, -1: follow the dip

static float gamma2(int i) {             // |S11|^2
  float re = measured[0][i][0], im = measured[0][i][1];
  return re * re + im * im;
}
static float swr_at(int i) {
  float g = vna_sqrtf(gamma2(i));
  if (g >= 0.999f) return 999.0f;
  return (1.0f + g) / (1.0f - g);
}

static int chart_x(int i, int n) { return CHART_X + i * (CHART_W - 1) / (n - 1); }
static int chart_y(float swr) {          // SWR 1 at the bottom, 4 and over at the top
  if (swr > 4.0f) swr = 4.0f;
  return CHART_Y + 1 + (int)((1.0f - (swr - 1.0f) / 3.0f) * (CHART_H - 3) + 0.5f);
}
static int chart_x_freq(uint32_t f, uint32_t f0, uint32_t f1) {
  if (f <= f0) return CHART_X;
  if (f >= f1) return CHART_X + CHART_W;
  return CHART_X + (int)((float)(f - f0) * CHART_W / (float)(f1 - f0) + 0.5f);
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

static void draw_battery(int x, int y) {         // x, y: top left of a 22 x 11 icon
  int mv = adc_vbat_read();
  if (mv <= 0) return;                           // no battery reading on this board
  int bars = (mv - BATTERY_EMPTY_MV) * 4 / (BATTERY_FULL_MV - BATTERY_EMPTY_MV) + 1;
  bars = bars < 0 ? 0 : bars > 4 ? 4 : bars;
  bool low = mv < BATTERY_LOW_MV;
  dt_color_t c = low ? C_HIGH : C_DIM;
  dt_frame(x, y, 19, 11, 1, c);
  dt_rect(x + 19, y + 3, 3, 5, c);
  for (int i = 0; i < bars; i++)
    dt_rect(x + 2 + i * 4, y + 2, 3, 7, low ? C_HIGH : C_FG);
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

  // Readout: SWR at the dip or the marker, its quality, the frequency
  dt_text(10, 27, &dt_font_small, C_DIM, DT_LEFT, marker < 0 ? "SWR AT DIP" : "SWR AT MARKER");
  if (!have_sweep) {
    dt_text(10, 56, &dt_font_head, C_FG, DT_LEFT, "Sweeping" DT_S_ELLIPSIS);
  } else {
    float swr = swr_at(mk);
    if (swr > 10.0f) dt_text(8, 36, &dt_font_huge, C_FG, DT_LEFT, ">10");
    else { plot_printf(s, sizeof s, "%.2f", swr); dt_text(8, 36, &dt_font_huge, C_FG, DT_LEFT, dt_strdup(s)); }
    const char *word, *note;
    dt_color_t qc;
    if (flat && marker < 0) { word = "FLAT"; note = "no dip in the sweep"; qc = C_DIM; }
    else if (swr <= 1.5f) { word = "GOOD"; note = "under 1.5:1"; qc = C_GOOD; }
    else if (swr <= 2.0f) { word = "OK"; note = "under 2:1"; qc = C_OK; }
    else if (swr <= 3.0f) { word = "HIGH"; note = "over 2:1"; qc = C_HIGH; }
    else { word = "VERY HIGH"; note = "over 3:1"; qc = C_HIGH; }
    dt_text(DT_W - 10, 48, &dt_font_head, qc, DT_RIGHT, word);
    dt_text(DT_W - 10, 69, &dt_font_small, C_DIM, DT_RIGHT, note);
    fmt_mhz(a, sizeof a, getFrequency(mk));
    plot_printf(s, sizeof s, "at %s", a);
    dt_text(10, 94, &dt_font_head, C_FG, DT_LEFT, dt_strdup(s));
  }

  // Details: R + jX, 2:1 width, return loss; or what an open means
  if (have_sweep && open) {
    dt_text(10, 120, &dt_font_head, C_OK, DT_LEFT, "Nothing on PORT 1?");
    dt_text(10, 142, &dt_font_small, C_DIM, DT_LEFT, "SWR is over 10 across the sweep");
  } else if (have_sweep) {
    static const char *const label[3] = {"R + jX", "2:1 width", "Return loss"};
    for (int r = 0; r < 3; r++) dt_text(10, 116 + r * 16, &dt_font_body, C_DIM, DT_LEFT, label[r]);
    // R + jX at the marker: Z = Z0 (1 + G) / (1 - G)
    float gr = measured[0][mk][0], gi = measured[0][mk][1];
    float den = (1.0f - gr) * (1.0f - gr) + gi * gi;
    float R = den > 1e-6f ? Z0 * (1.0f - gr * gr - gi * gi) / den : 1e6f;
    float X = den > 1e-6f ? Z0 * 2.0f * gi / den : 0.0f;
    if (R > 9999.0f || R < -9999.0f || X > 9999.0f || X < -9999.0f) plot_printf(s, sizeof s, "over 9999 " DT_S_OHM);
    else plot_printf(s, sizeof s, R >= 1000.0f || X >= 1000.0f || X <= -1000.0f ? "%.0f %s j%.0f " DT_S_OHM : "%.1f %s j%.1f " DT_S_OHM,
                     R, X < 0 ? DT_S_MINUS : "+", X < 0 ? -X : X);
    dt_text(DT_W - 10, 116, &dt_font_body, C_FG, DT_RIGHT, dt_strdup(s));

    // 2:1 width around the dip; "over" when it runs off the sweep
    if (lo_swr > 2.0f) plot_printf(s, sizeof s, "none under 2:1");
    else {
      int l = dip, r = dip;
      while (l > 0 && swr_at(l - 1) <= 2.0f) l--;
      while (r < n - 1 && swr_at(r + 1) <= 2.0f) r++;
      fmt_delta(a, sizeof a, getFrequency(r) - getFrequency(l));
      plot_printf(s, sizeof s, "%s%s", l == 0 || r == n - 1 ? "over " : "", a);
    }
    dt_text(DT_W - 10, 132, &dt_font_body, C_FG, DT_RIGHT, dt_strdup(s));

    float g2 = gamma2(mk);                       // return loss = -10 log10 |G|^2
    if (g2 < 1e-6f) plot_printf(s, sizeof s, "over 60 dB");
    else plot_printf(s, sizeof s, "%.1f dB", -vna_log10f_x_10(g2));
    dt_text(DT_W - 10, 148, &dt_font_body, C_FG, DT_RIGHT, dt_strdup(s));
  }

  // Dip line: where the dip is, relative to the sweep and the band
  if (have_sweep && !open) {
    uint32_t fd = getFrequency(dip);
    if (flat) plot_printf(s, sizeof s, "No dip: flat across the sweep");
    else if (dip == 0) plot_printf(s, sizeof s, "Dip is below this sweep");
    else if (dip == n - 1) plot_printf(s, sizeof s, "Dip is above this sweep");
    else if (!band) { fmt_mhz(a, sizeof a, fd); plot_printf(s, sizeof s, "Dip at %s", a); }
    else if (fd < band->lo) { fmt_delta(a, sizeof a, band->lo - fd); plot_printf(s, sizeof s, "Dip %s below the band", a); }
    else if (fd > band->hi) { fmt_delta(a, sizeof a, fd - band->hi); plot_printf(s, sizeof s, "Dip %s above the band", a); }
    else {
      uint32_t c = band->lo + (band->hi - band->lo) / 2;
      fmt_delta(a, sizeof a, fd < c ? c - fd : fd - c);
      plot_printf(s, sizeof s, "Dip in band, %s %s centre", a, fd < c ? "below" : "above");
    }
    dt_text(10, 166, &dt_font_small, C_ACCENT, DT_LEFT, dt_strdup(s));
  }

  // Chart: the band shaded, a dashed 2:1 line, the SWR, the dip dot, the marker
  if (band) {
    int bx = chart_x_freq(band->lo, f0, f1);
    dt_rect(bx, CHART_Y, chart_x_freq(band->hi, f0, f1) - bx, CHART_H, C_BAND);
  }
  int y2 = chart_y(2.0f);
  dt_hdash(CHART_X, y2, CHART_W, 1, 3, 3, C_GRID);
  dt_text(CHART_X + 2, y2 - 12, &dt_font_tiny, C_DIM, DT_LEFT, "2:1");
  dt_hline(CHART_X, CHART_Y + CHART_H, CHART_W, 1, C_GRID);
  int16_t *xy = have_sweep ? dt_points(n) : NULL;
  if (xy) {
    for (int i = 0; i < n; i++) {
      xy[2 * i]     = chart_x(i, n);
      xy[2 * i + 1] = chart_y(swr_at(i));
    }
    if (marker >= 0) dt_vline(xy[2 * mk], CHART_Y, CHART_H, 1, C_FG);
    dt_polyline(xy, n, 2, C_ACCENT);
    if (!open && !flat) dt_circle(xy[2 * dip] * 16, xy[2 * dip + 1] * 16, 3 * 16, 3, C_FG);
  }
  fmt_mhz_short(a, sizeof a, f0);
  dt_text(CHART_X, CHART_Y + CHART_H + 3, &dt_font_tiny, C_DIM, DT_LEFT, dt_strdup(a));
  dt_text(CHART_X + CHART_W / 2, CHART_Y + CHART_H + 3, &dt_font_tiny, C_DIM, DT_CENTER, "MHz");
  fmt_mhz_short(a, sizeof a, f1);
  dt_text(CHART_X + CHART_W, CHART_Y + CHART_H + 3, &dt_font_tiny, C_DIM, DT_RIGHT, dt_strdup(a));

  // Keys
  static const char *const key[3] = {"BAND", "CAL", "MENU"};
  for (int k = 0; k < 3; k++) {
    int kx = k * 81, kw = k == 2 ? DT_W - kx : 79;
    dt_rect(kx, KEYS_Y, kw, KEYS_H, k == 2 ? C_ACCENT : C_KEY);
    dt_text(kx + kw / 2, KEYS_Y + 13, &dt_font_bold, k == 2 ? C_ACCENT_FG : C_FG, DT_CENTER, key[k]);
  }
}

// The band picker, starting on the group of the band on show
static void open_band_picker(void) {
  const band_t *b = band_of_sweep(getFrequency(0), getFrequency(sweep_points - 1));
  go(SCR_GROUPS, b ? b->group : BAND_HF);
}

// Jog: the marker; push: the menu; hold: the marker back to the dip.
// Tap the chart: the marker there. BAND or the band name: the band picker.
// CAL and MENU open screens still to come (#16, the menu).
static void main_input(const ui_event_t *e) {
  int n = sweep_points;
  switch (e->type) {
    case UI_EV_STEP: {
      int m = (marker < 0 ? dip : marker) + e->dir * e->steps;
      marker = m < 0 ? 0 : m >= n ? n - 1 : m;
      break;
    }
    case UI_EV_PUSH:
      return;                                       // the menu
    case UI_EV_HOLD:
      if (marker < 0) return;
      marker = -1;
      break;
    case UI_EV_TAP:
      if (e->y >= CHART_Y - 8 && e->y < CHART_Y + CHART_H + 16 && e->x >= CHART_X - 8 && e->x < CHART_X + CHART_W + 8) {
        int m = ((e->x - CHART_X) * (n - 1) + (CHART_W - 1) / 2) / (CHART_W - 1);
        marker = m < 0 ? 0 : m >= n ? n - 1 : m;
        break;
      }
      if ((e->y >= KEYS_Y && e->x < 80) || (e->y < STATUS_H && e->x < 160)) { open_band_picker(); return; }
      return;                                       // CAL and MENU: the screens to come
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
  int16_t *xy = dt_points(3);
  if (xy) {
    xy[0] = 22; xy[1] = 9; xy[2] = 15; xy[3] = 16; xy[4] = 22; xy[5] = 23;
    dt_polyline(xy, 3, 2, C_ACCENT);
  }
  dt_text(40, 7, &dt_font_bold, C_FG, DT_LEFT, title);
}
static bool title_back_hit(const ui_event_t *e) { return e->y < TITLE_H && e->x < 48; }

static void tile(int x, int y, int w, int h, bool focused) {
  dt_rect(x, y, w, h, C_KEY);
  if (focused) dt_frame(x, y, w, h, 2, C_ACCENT);
}

// The table's bands in group g: their indices, n of them
static int bands_in(int g, uint8_t *idx) {
  int n = 0;
  for (int i = 0; i < band_count; i++)
    if (band_table[i].group == g) idx[n++] = i;
  return n;
}

static void groups_build(void) {
  dt_gfx_begin(C_BG);
  title_bar("Band");
  for (int g = 0; g < 4; g++) {
    int x = TILE_GAP + (g % 2) * (TILE_W + TILE_GAP), y = TITLE_H + TILE_GAP + (g / 2) * (GROUP_H + TILE_GAP);
    tile(x, y, TILE_W, GROUP_H, g == focus);
    dt_text(x + 10, y + 12, &dt_font_head, C_FG, DT_LEFT, group_name[g]);
    // Its bands, wrapped to the tile: "160m, 80m, 60m, ..."
    uint8_t idx[16]; int n = bands_in(g, idx), ly = y + 38;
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
    case UI_EV_HOLD: go(SCR_MAIN, 0); return;
    case UI_EV_TAP:
      if (title_back_hit(e)) { go(SCR_MAIN, 0); return; }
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
  uint8_t idx[16]; int n = bands_in(group, idx);
  dt_gfx_begin(C_BG);
  plot_printf(s, sizeof s, "%s bands", group_name[group]);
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
  uint8_t idx[16]; bands_in(group, idx);
  uint32_t a, z; band_sweep(&band_table[idx[k]], &a, &z);
  select_range(a, z);
  have_sweep = false;                              // "Sweeping..." until the new sweep is in
  marker = -1;
  go(SCR_MAIN, 0);
}

static void bands_input(const ui_event_t *e) {
  uint8_t idx[16]; int n = bands_in(group, idx);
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
// The screen on show
//*******************************************************************************
// Show screen scr with tile f highlighted (bands: -1 for the band on show)
static void go(uint8_t scr, int f) {
  if (scr == SCR_BANDS && f < 0) {
    const band_t *on = band_of_sweep(getFrequency(0), getFrequency(sweep_points - 1));
    uint8_t idx[16]; int n = bands_in(group, idx);
    f = 0;
    for (int k = 0; k < n; k++) if (&band_table[idx[k]] == on) f = k;
  }
  screen = scr;
  focus = f;
  request_to_redraw(REDRAW_CLRSCR);
}

void screen_build(void) {
  switch (screen) {
    case SCR_GROUPS: groups_build(); break;
    case SCR_BANDS:  bands_build(); break;
    default:         main_build(); break;
  }
}
void screen_input(const ui_event_t *e) {
  switch (screen) {
    case SCR_GROUPS: groups_input(e); break;
    case SCR_BANDS:  bands_input(e); break;
    default:         main_input(e); break;
  }
}
void screen_sweep_done(void) { have_sweep = true; }

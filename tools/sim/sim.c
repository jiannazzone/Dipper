/*
 * Dipper's PC simulator: draws the screens (screens.c) through dt_gfx, as on
 * the H, for scripted sweeps and input events, and writes each frame as a
 * 240 x 320 PNG. A frame fails the run if its display list overflows, its
 * text would not fit the H's display-list memory, or two texts overlap.
 *
 *   make sim            # writes the PNGs to build/sim
 *
 * GPL v3 or later, same as NanoVNA-D.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <sys/stat.h>
#include "sim_env.h"
#include "screens.h"
#include "bands.h"

// dt_gfx.h declares these for the H (vna_math.c); the host has libm
#undef vna_sqrtf
float vna_sqrtf(float x) { return sqrtf(x); }
float vna_atan2f(float y, float x) { return atan2f(y, x); }
float vna_log10f_x_10(float x) { return 10.0f * log10f(x); }

//------------------------------------------------------------------------------
// Simulated firmware state
//------------------------------------------------------------------------------
float    measured[1][SWEEP_POINTS_MAX][2];
uint16_t sim_sweep_points = SWEEP_POINTS_MAX, sim_cal_status = CALSTAT_APPLY;
int      sim_vbat_mv = 3950;
freq_t   sim_cal_f0, sim_cal_f1;
static double f_start, f_stop;
static int redraws;

freq_t getFrequency(uint16_t i) { return (freq_t)(f_start + (f_stop - f_start) * i / (sweep_points - 1) + 0.5); }
void request_to_redraw(uint16_t mask) { (void)mask; redraws++; }
int adc_vbat_read(void) { return sim_vbat_mv; }
sim_config_t config;
static int config_saves, touch_cals;
int  config_save(void) { config_saves++; return 0; }
void si5351_set_band_mode(uint16_t t) { (void)t; }
static void shot(const char *name);
static const char *touch_shots[2];       // draw touch calibration's targets as these frames
static bool touch_skip;                  // the jog pushed at the first target
bool ui_touch_cal_exec(void) {
  touch_cals++;
  for (int n = 0; n < 2; n++) {
    screen_touch_target(n);
    if (touch_shots[n]) shot(touch_shots[n]);
    if (touch_skip) break;
  }
  screen_touch_target(-1);
  return !touch_skip;
}

// The simulated flash's calibration slots (as cal_store.c): a range, its
// save counter, or a band's raw readings staged for a pass (#43)
#define SIM_SLOTS 27
static struct { freq_t a, z; uint32_t seq; bool staged; float raw[3][51][2]; } sim_slot[SIM_SLOTS];
static uint32_t sim_seq;
static bool sim_valid(int i) { return sim_slot[i].z != 0 && !sim_slot[i].staged; }
int caldata_find(freq_t start, freq_t stop, bool exact) {
  int best = -1;
  for (int i = 0; i < SIM_SLOTS; i++) {
    if (!sim_valid(i)) continue;
    freq_t a = sim_slot[i].a, z = sim_slot[i].z;
    if (exact ? (a != start || z != stop) : (a > start || z < stop)) continue;
    if (best < 0 || z - a < sim_slot[best].z - sim_slot[best].a) best = i;
  }
  return best;
}
void select_range(freq_t start, freq_t stop) {                  // as main.c
  int c = caldata_find(start, stop, true);
  if (c < 0) c = caldata_find(start, stop, false);
  if (c >= 0) {                                   // its calibration, and the points saved with it
    sim_cal_status = CALSTAT_APPLY; sim_cal_f0 = sim_slot[c].a; sim_cal_f1 = sim_slot[c].z;
    sim_sweep_points = SWEEP_POINTS_MAX;
  } else
    sim_cal_status = 0;                           // the points kept
  f_start = start; f_stop = stop;
}
int caldata_slot_free(uint32_t taken) {
  for (int i = 0; i < SIM_SLOTS; i++) if (!(taken & (1u << i)) && !sim_valid(i)) return i;
  return -1;
}
int caldata_slot_oldest(uint32_t taken) {
  int best = -1;
  for (int i = 0; i < SIM_SLOTS; i++)
    if (sim_valid(i) && !(taken & (1u << i)) && (best < 0 || sim_slot[i].seq < sim_slot[best].seq)) best = i;
  return best;
}
static void sim_put(freq_t a, freq_t z) {          // a calibration saved over a..z
  int i = caldata_slot_free(0);
  sim_slot[i].a = a; sim_slot[i].z = z; sim_slot[i].seq = ++sim_seq; sim_slot[i].staged = false;
}
static int sim_cal_count(void) { int n = 0; for (int i = 0; i < SIM_SLOTS; i++) n += sim_valid(i); return n; }
int caldata_stage(uint32_t id, freq_t start, freq_t stop, int type, const float (*raw)[2]) {
  if (!(sim_slot[id].staged && sim_slot[id].a == start && sim_slot[id].z == stop)) {
    memset(&sim_slot[id], 0, sizeof sim_slot[id]);
    sim_slot[id].staged = true; sim_slot[id].a = start; sim_slot[id].z = stop;
  }
  memcpy(sim_slot[id].raw[type], raw, sizeof sim_slot[id].raw[type]);
  return 0;
}
int caldata_staged(uint32_t id, freq_t start, freq_t stop, int type, float (*raw)[2]) {
  if (!(sim_slot[id].staged && sim_slot[id].a == start && sim_slot[id].z == stop)) return -1;
  memcpy(raw, sim_slot[id].raw[type], sizeof sim_slot[id].raw[type]);
  return 0;
}
void caldata_erase(uint32_t id) { memset(&sim_slot[id], 0, sizeof sim_slot[id]); }
static void sim_cal_band(const char *name);

static const band_t *band_named(const char *name) {
  for (int i = 0; i < band_count; i++)
    if (!strcmp(band_table[i].name, name)) return &band_table[i];
  fprintf(stderr, "no band %s\n", name); exit(1);
}
static void sim_cal_band(const char *name) {
  uint32_t a, z; band_sweep(band_named(name), &a, &z);
  sim_put(a, z);
}
void set_cw(freq_t f, uint16_t points) { f_start = f_stop = f; sim_sweep_points = points; }

// Sweep a band from the table, as the band picker does
static void set_band(const char *name) {
  uint32_t a, z; band_sweep(band_named(name), &a, &z);
  select_range(a, z);
}

// Calibrating: the part on PORT 1, and its raw reading (100 ps of connector
// delay each way, 5 % loss, the bridge's directivity error)
float sim_cal_data[3][SWEEP_POINTS_MAX][2];
static int sim_part = CAL_OPEN;
void cal_collect(uint16_t type) {
  double g = sim_part == CAL_OPEN ? 0.95 : sim_part == CAL_SHORT ? -0.95 : 0.0;
  for (int i = 0; i < sweep_points; i++) {
    double ph = -2 * 3.14159265358979 * getFrequency(i) * 200e-12;
    sim_cal_data[type][i][0] = (float)(g * cos(ph) + 0.08);
    sim_cal_data[type][i][1] = (float)(g * sin(ph) + 0.02);
  }
  sim_cal_f0 = getFrequency(0); sim_cal_f1 = getFrequency(sweep_points - 1);
  sim_cal_status = 0;
}
void cal_done(void) { sim_cal_status = CALSTAT_APPLY; }

// The generator check on an Si5351 board: the MS5351 plan asks it for
// 300-400 MHz on the fundamental (PLL too fast), the SWC5351 plan for a
// fixed PLL too fast below 130 MHz and the fundamental to 588 MHz
static int sim_chip = 0;
void generator_test(int8_t db[3][GEN_TEST_POINTS]) {
  for (int m = 0; m < 3; m++)
    for (int i = 0; i < GEN_TEST_POINTS; i++) {
      double f = GEN_TEST_START + (double)(GEN_TEST_STOP - GEN_TEST_START) * i / (GEN_TEST_POINTS - 1);
      int level = -20 - (int)(f / 100e6) - (i * 7 % 3);          // a slow fall, a little ripple
      bool out = false;
      if (sim_chip == 0 && m == 1) out = f > 300e6 && f <= 400e6;
      if (sim_chip == 0 && m == 2) out = f <= 130e6 || (f > 300e6 && f <= 588e6);
      if (sim_chip == 1 && m == 2) out = f > 400e6 && f <= 588e6;
      db[m][i] = (int8_t)(out ? level - 35 : level);
    }
}
int caldata_slot_for(freq_t start, freq_t stop) {
  int c = caldata_find(start, stop, true);
  if (c < 0) c = caldata_slot_free(0);
  return c >= 0 ? c : caldata_slot_oldest(0);
}
int caldata_save(uint32_t id) {
  sim_slot[id].a = sim_cal_f0; sim_slot[id].z = sim_cal_f1; sim_slot[id].seq = ++sim_seq; sim_slot[id].staged = false;
  return 0;
}
// One pass (#43), as main.c: measure raw over a..z; then save a band's terms
static int sim_raw_sweeps;
void cal_measure_raw(freq_t start, freq_t stop, uint16_t points, int type) {
  f_start = start; f_stop = stop; sim_sweep_points = points;
  cal_collect(type);
  sim_raw_sweeps++;
}
void cal_compute_save(freq_t start, freq_t stop, uint16_t points, uint32_t id) {
  sim_cal_f0 = start; sim_cal_f1 = stop; sim_cal_status = CALSTAT_APPLY; sim_sweep_points = points;
  caldata_save(id);
}

// S11 of a series RLC antenna: resonance f0, radiation resistance r, Q
static void sweep_antenna(double f0, double r, double q) {
  for (int i = 0; i < sweep_points; i++) {
    double f = getFrequency(i), x = r * q * (f / f0 - f0 / f);
    double nr = r - 50, dr = r + 50, den = dr * dr + x * x;   // (Z - 50) / (Z + 50)
    measured[0][i][0] = (nr * dr + x * x) / den;
    measured[0][i][1] = (x * dr - nr * x) / den;
  }
  screen_sweep_done();
}
// An end-fed half wave for 40 m: dips near 7.1 MHz and its harmonics, each a
// little high in frequency, as a real one runs; high SWR between them
static void sweep_efhw(void) {
  for (int i = 0; i < sweep_points; i++) {
    double f = getFrequency(i);
    int k = (int)(f / 7.1e6 + 0.5); if (k < 1) k = 1;
    double f0 = 7.1e6 * k * (1 + 0.004 * (k - 1)), r = 45 + 8 * k, q = 12;
    double x = r * q * (f / f0 - f0 / f), nr = r - 50, dr = r + 50, den = dr * dr + x * x;
    measured[0][i][0] = (nr * dr + x * x) / den;
    measured[0][i][1] = (x * dr - nr * x) / den;
  }
  screen_sweep_done();
}
static void sweep_constant(double re, double im) {
  for (int i = 0; i < sweep_points; i++) { measured[0][i][0] = re; measured[0][i][1] = im; }
  screen_sweep_done();
}

//------------------------------------------------------------------------------
// Rendering and PNG output
//------------------------------------------------------------------------------
static uint8_t frame[DT_LCD_H][DT_LCD_W][3];
// More than the H's SCREEN_GFX_MEMORY: a primitive is larger with 64-bit
// pointers. The H's limit on text is checked in shot().
static uint8_t gfx_mem[8192];
_Static_assert(SCREEN_TEXT_ROOM > 0 && SCREEN_TEXT_ROOM <= DT_TEXT_POOL, "SCREEN_TEXT_ROOM");
static uint16_t strip[2][DT_LCD_W];          // two, as ui.c: one drawn while the other is sent

static uint16_t *flush(int y, int h, const uint16_t *buf) {
  for (int r = 0; r < h; r++)
    for (int c = 0; c < DT_LCD_W; c++) {
      uint16_t v = buf[r * DT_LCD_W + c];
      v = (uint16_t)((v >> 8) | (v << 8));                     // the LCD's byte order
      frame[y + r][c][0] = (v >> 11) << 3 | (v >> 13);
      frame[y + r][c][1] = ((v >> 5) & 63) << 2 | ((v >> 9) & 3);
      frame[y + r][c][2] = (v & 31) << 3 | ((v >> 2) & 7);
    }
  return buf == strip[0] ? strip[1] : strip[0];
}

static uint32_t crc_table[256];
static uint32_t crc(uint32_t c, const uint8_t *p, size_t n) {
  if (!crc_table[1])
    for (uint32_t i = 0; i < 256; i++) { uint32_t k = i; for (int j = 0; j < 8; j++) k = k & 1 ? 0xEDB88320 ^ (k >> 1) : k >> 1; crc_table[i] = k; }
  c = ~c;
  while (n--) c = crc_table[(c ^ *p++) & 0xFF] ^ (c >> 8);
  return ~c;
}
static void put32(uint8_t *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static void chunk(FILE *o, const char *type, const uint8_t *d, uint32_t n) {
  uint8_t h[8]; put32(h, n); memcpy(h + 4, type, 4);
  fwrite(h, 1, 8, o); if (n) fwrite(d, 1, n, o);
  uint32_t c = crc(crc(0, h + 4, 4), d, n);
  uint8_t t[4]; put32(t, c); fwrite(t, 1, 4, o);
}
// PNG with uncompressed (stored) deflate blocks: no zlib needed
static void write_png(const char *path) {
  enum { ROW = 1 + DT_LCD_W * 3, RAW = ROW * DT_LCD_H };
  static uint8_t raw[RAW], z[2 + RAW + (RAW / 65535 + 1) * 5 + 4];
  for (int y = 0; y < DT_LCD_H; y++) { raw[y * ROW] = 0; memcpy(&raw[y * ROW + 1], frame[y], DT_LCD_W * 3); }
  size_t n = 0, pos = 0;
  z[n++] = 0x78; z[n++] = 0x01;
  while (pos < RAW) {
    uint32_t len = RAW - pos > 65535 ? 65535 : RAW - pos;
    z[n++] = pos + len == RAW; z[n++] = len; z[n++] = len >> 8; z[n++] = ~len; z[n++] = ~len >> 8;
    memcpy(&z[n], &raw[pos], len); n += len; pos += len;
  }
  uint32_t a = 1, b = 0;
  for (size_t i = 0; i < RAW; i++) { a = (a + raw[i]) % 65521; b = (b + a) % 65521; }
  put32(&z[n], b << 16 | a); n += 4;
  uint8_t ihdr[13]; put32(ihdr, DT_LCD_W); put32(ihdr + 4, DT_LCD_H);
  ihdr[8] = 8; ihdr[9] = 2; ihdr[10] = ihdr[11] = ihdr[12] = 0;      // 8-bit RGB
  FILE *o = fopen(path, "wb");
  if (!o) { perror(path); exit(1); }
  fwrite("\x89PNG\r\n\x1a\n", 1, 8, o);
  chunk(o, "IHDR", ihdr, 13); chunk(o, "IDAT", z, (uint32_t)n); chunk(o, "IEND", NULL, 0);
  fclose(o);
}

static const char *out_dir = "build/sim";
static int fails, frames;

// Draw the screen as the H would, save it, and check the display list
static void shot(const char *name) {
  dt_gfx_set_memory(gfx_mem, sizeof gfx_mem);
  screen_build();
  dt_gfx_render(0, DT_LCD_H, strip[0], DT_LCD_W, flush);
  char path[256], why[200];
  snprintf(path, sizeof path, "%s/%s.png", out_dir, name);
  write_png(path);
  int np, npt, ntx; dt_gfx_usage(&np, &npt, &ntx);
  printf("%-22s prims %3d/%d  points %3d/%d  text %4d/%d  %s\n", name, np, DT_MAX_PRIMS, npt, DT_MAX_POINTS,
         ntx, SCREEN_TEXT_ROOM, dt_gfx_overflow() ? "OVERFLOW" : "ok");
  if (dt_gfx_overflow()) fails++;
  if (ntx > SCREEN_TEXT_ROOM) { printf("  FAIL text: %d bytes, the H has room for %d\n", ntx, SCREEN_TEXT_ROOM); fails++; }
  if (dt_gfx_text_overlap(why, sizeof why)) { printf("  FAIL text overlap: %s\n", why); fails++; }
  if (dt_gfx_missing_glyph(why, sizeof why)) { printf("  FAIL missing glyph: %s\n", why); fails++; }
  frames++;
}

// The wizard draws "Measuring..." before its sweep: saved as this frame
static const char *draw_now_name;
void ui_draw_now(void) { if (draw_now_name) shot(draw_now_name); }

static void ev(uint8_t type, int dir, int steps, int x, int y) {
  ui_event_t e = {type, (int8_t)dir, (uint8_t)steps, (int16_t)x, (int16_t)y};
  screen_input(&e);
}

// The menu's rows (Band, All-HF scan, Tune, Calibrate, Settings, Help), 48 px each
enum { M_BAND, M_SCAN, M_TUNE, M_CAL, M_SETTINGS, M_HELP };
static void menu_tap(int row) { ev(UI_EV_TAP, 0, 0, 120, 32 + 48 * row + 24); }
// From the menu to the SWR screen on the band on show: Band, its group, it
static void band_again(void) {
  menu_tap(M_BAND); ev(UI_EV_PUSH, 0, 0, 0, 0); ev(UI_EV_PUSH, 0, 0, 0, 0);
}

int main(int argc, char **argv) {
  if (argc > 1) out_dir = argv[1];
  mkdir("build", 0755); mkdir(out_dir, 0755);

  // The band picker has room for 10 tiles a group (and All-HF scan for 12 HF bands)
  for (int g = 0; g < 4; g++) {
    int n = 0;
    for (int i = 0; i < band_count; i++) n += band_table[i].group == g;
    if (n > 10) { printf("  FAIL group %d has %d bands: the band picker shows 10\n", g, n); fails++; }
  }

  sim_cal_band("20m"); sim_cal_band("2m"); sim_cal_band("70cm"); sim_cal_band("GMRS/FRS");
  sim_put(ALL_HF_START, ALL_HF_STOP);

  set_band("20m");
  shot("00-boot-menu");                                // power up: the menu, Band highlighted
  ev(UI_EV_PUSH, 0, 0, 0, 0); ev(UI_EV_PUSH, 0, 0, 0, 0); ev(UI_EV_PUSH, 0, 0, 0, 0);   // Band, HF, 20m
  shot("00b-boot-20m-sweeping");                       // no sweep yet

  sweep_antenna(14.12e6, 44, 20);                     // a 20 m dipole, dip in band
  shot("01-dipole-20m");
  ev(UI_EV_STEP, 1, 3, 0, 0); ev(UI_EV_STEP, 1, 3, 0, 0); ev(UI_EV_STEP, 1, 3, 0, 0);
  shot("02-marker-jog");
  ev(UI_EV_TAP, 0, 0, 200, 220);
  shot("03-marker-tap");
  ev(UI_EV_PUSH, 0, 0, 0, 0);
  shot("04-push-back-to-dip");

  sweep_antenna(13.93e6, 44, 20);                     // too long: dip below the band
  shot("05-dip-below-band");
  sweep_antenna(13.60e6, 30, 25);                     // dip below the sweep
  shot("06-dip-below-sweep");
  sweep_constant(0.999, 0.0);                         // nothing connected: an open
  shot("07-nothing-connected");
  sweep_constant(0.01, 0.005);                        // a dummy load: flat and low
  shot("08-dummy-load");

  set_band("6m");                                     // no calibration covers 6 m
  sweep_antenna(50.4e6, 60, 18);
  shot("09-no-cal-6m");
  set_band("40m");                                    // the All HF calibration: CAL ~
  sweep_antenna(7.12e6, 60, 18);
  shot("10-cal-interpolated-40m");

  ev(UI_EV_STEP, 1, 200, 0, 0);                       // marker to the last point (100)
  shot("11-marker-at-end");
  set_band("70cm"); sim_sweep_points = 51;
  sweep_antenna(441e6, 50, 12);                       // 70 cm, 51 points: the marker
  shot("12-70cm-51-points");                          // comes back to point 50
  ev(UI_EV_PUSH, 0, 0, 0, 0);

  select_range(1000000, 30000000); sim_sweep_points = 101;
  sweep_antenna(9.2e6, 55, 4);                        // a custom range, no band
  shot("13-custom-range");

  set_band("GMRS/FRS"); sim_vbat_mv = 3250;           // long band name, low battery
  sweep_antenna(465e6, 50, 10);
  shot("14-gmrs-battery-low");
  sim_vbat_mv = 3950;

  // Band picker: BAND key, groups, bands, pick one
  set_band("20m"); sweep_antenna(14.12e6, 44, 20);
  ev(UI_EV_TAP, 0, 0, 40, 300);                       // BAND
  shot("20-groups");                                  // HF highlighted
  ev(UI_EV_STEP, 1, 1, 0, 0);
  shot("21-groups-jog-vhf");
  ev(UI_EV_HOLD, 0, 0, 0, 0);                         // back to the main screen
  shot("22-hold-back-to-main");
  ev(UI_EV_TAP, 0, 0, 30, 10);                        // the band name
  ev(UI_EV_PUSH, 0, 0, 0, 0);                         // HF
  shot("23-hf-bands");                                // 20m highlighted, cal on 20m
  ev(UI_EV_STEP, 1, 2, 0, 0);
  shot("24-hf-bands-jog");                            // 15m
  ev(UI_EV_PUSH, 0, 0, 0, 0);                         // pick 15m: All HF calibration
  shot("25-picked-15m-sweeping");
  sweep_antenna(21.25e6, 50, 15);
  shot("26-15m");
  ev(UI_EV_TAP, 0, 0, 40, 300);                       // BAND: HF highlighted
  ev(UI_EV_STEP, -1, 1, 0, 0);                        // up from the first group
  shot("26a-groups-wrap-to-other");                   // wraps to Other
  ev(UI_EV_STEP, 1, 1, 0, 0);                         // and back down to HF
  ev(UI_EV_PUSH, 0, 0, 0, 0);                         // HF bands, 15m highlighted
  ev(UI_EV_STEP, 1, 3, 0, 0);                         // 12m, 10m (the last), then
  shot("26b-hf-bands-wrap-to-160m");                  // wraps to 160m
  ev(UI_EV_HOLD, 0, 0, 0, 0); ev(UI_EV_HOLD, 0, 0, 0, 0);
  ev(UI_EV_TAP, 0, 0, 40, 300);
  ev(UI_EV_TAP, 0, 0, 180, 100);                      // VHF tile
  shot("27-vhf-bands");
  ev(UI_EV_TAP, 0, 0, 10, 10);                        // back chevron
  ev(UI_EV_TAP, 0, 0, 60, 220);                       // UHF tile
  shot("28-uhf-bands");
  ev(UI_EV_HOLD, 0, 0, 0, 0);
  ev(UI_EV_TAP, 0, 0, 180, 220);                      // Other tile
  shot("29-other-bands");
  ev(UI_EV_HOLD, 0, 0, 0, 0); ev(UI_EV_HOLD, 0, 0, 0, 0);
  shot("30-back-to-main");
  ev(UI_EV_HOLD, 0, 0, 0, 0);                         // up to the menu, Band highlighted
  ev(UI_EV_PUSH, 0, 0, 0, 0);                         // Band, from the menu
  shot("30a-band-from-menu");
  ev(UI_EV_HOLD, 0, 0, 0, 0);                         // back: the menu, Band highlighted
  shot("30b-picker-back-to-menu");
  band_again();                                       // 20m

  // Calibration wizard: 20 m, with a wrong part on the way
  set_band("20m"); sweep_antenna(14.12e6, 44, 20);
  ev(UI_EV_TAP, 0, 0, 120, 300);                      // CAL
  shot("40-cal-open");
  sim_part = CAL_OPEN; draw_now_name = "41-cal-measuring-open";
  ev(UI_EV_PUSH, 0, 0, 0, 0);
  draw_now_name = NULL;
  shot("42-cal-short");
  ev(UI_EV_PUSH, 0, 0, 0, 0);                         // still the OPEN on the port
  shot("43-cal-wrong-open-not-short");
  ev(UI_EV_STEP, 1, 1, 0, 0);
  shot("44-cal-wrong-use-it-highlighted");
  ev(UI_EV_STEP, 1, 1, 0, 0);                         // wraps back to TRY AGAIN
  sim_part = CAL_SHORT;
  ev(UI_EV_TAP, 0, 0, 60, 300);                       // TRY AGAIN, with the SHORT on
  shot("45-cal-load");
  sim_part = CAL_LOAD;
  ev(UI_EV_TAP, 0, 0, 120, 300);                      // MEASURE LOAD
  shot("46-cal-done-20m");
  ev(UI_EV_PUSH, 0, 0, 0, 0);
  shot("47-main-after-cal-sweeping");
  sweep_antenna(14.12e6, 44, 20);
  shot("48-main-after-cal");

  // 6 m had no calibration: calibrate it, and the picker marks it
  set_band("6m"); sweep_antenna(50.4e6, 60, 18);
  ev(UI_EV_TAP, 0, 0, 120, 300);
  sim_part = CAL_OPEN;  ev(UI_EV_PUSH, 0, 0, 0, 0);
  sim_part = CAL_SHORT; ev(UI_EV_PUSH, 0, 0, 0, 0);
  sim_part = CAL_LOAD;  ev(UI_EV_PUSH, 0, 0, 0, 0);
  ev(UI_EV_PUSH, 0, 0, 0, 0);
  sweep_antenna(50.4e6, 60, 18);
  shot("49-main-6m-calibrated");
  ev(UI_EV_TAP, 0, 0, 40, 300); ev(UI_EV_PUSH, 0, 0, 0, 0);   // BAND, VHF (on show)
  shot("50-vhf-bands-6m-cal");
  ev(UI_EV_HOLD, 0, 0, 0, 0); ev(UI_EV_HOLD, 0, 0, 0, 0);

  // 40 m on All HF: a SHORT where the OPEN goes, then back out: CAL ~ again
  set_band("40m"); sweep_antenna(7.12e6, 60, 18);
  ev(UI_EV_TAP, 0, 0, 120, 300);
  sim_part = CAL_SHORT; ev(UI_EV_PUSH, 0, 0, 0, 0);
  shot("51-cal-wrong-short-not-open");
  ev(UI_EV_HOLD, 0, 0, 0, 0);
  sweep_antenna(7.12e6, 60, 18);
  shot("52-cal-cancelled-40m");

  // Menu and All-HF scan, with a 40 m end-fed half wave
  set_band("20m"); sweep_efhw();
  ev(UI_EV_TAP, 0, 0, 200, 300);                      // MENU
  shot("60-menu");
  sim_vbat_mv = 3250;                                 // the menu's battery, low
  shot("60a-menu-battery-low");
  sim_vbat_mv = 3950;
  ev(UI_EV_STEP, 1, 1, 0, 0);
  shot("61-menu-jog-scan");
  ev(UI_EV_PUSH, 0, 0, 0, 0);                         // All-HF scan: sweeping 160m
  shot("62-scan-start");
  for (int k = 0; k < 4; k++) sweep_efhw();
  shot("63-scan-half");                               // 160m to 30m in, 20m sweeping
  for (int k = 0; k < 6; k++) sweep_efhw();
  shot("64-scan-done");                               // back on 20m's range
  ev(UI_EV_STEP, 1, 7, 0, 0);                         // from SCAN AGAIN to 15m
  shot("65-scan-jog-15m");
  ev(UI_EV_PUSH, 0, 0, 0, 0);                         // open 15m
  sweep_efhw();
  shot("66-main-15m-from-scan");

  // Without the All HF calibration: the scan asks first, and CALIBRATE does
  // every HF band in one pass (#43)
  for (int i = 0; i < SIM_SLOTS; i++)
    if (sim_slot[i].a == ALL_HF_START) caldata_erase(i);
  ev(UI_EV_HOLD, 0, 0, 0, 0); ev(UI_EV_STEP, 1, 1, 0, 0); ev(UI_EV_PUSH, 0, 0, 0, 0);
  shot("67-scan-prompt");                             // which bands, CALIBRATE highlighted
  ev(UI_EV_PUSH, 0, 0, 0, 0);                         // CALIBRATE: the HF pass
  shot("68-pass-hf-open");
  ev(UI_EV_HOLD, 0, 0, 0, 0);                         // cancel: back to the prompt, on 15m
  shot("68a-pass-cancelled");
  ev(UI_EV_STEP, -1, 1, 0, 0); ev(UI_EV_PUSH, 0, 0, 0, 0);    // SCAN ANYWAY
  for (int k = 0; k < 10; k++) sweep_efhw();
  shot("68b-scan-no-cal");                            // "no cal" in words
  ev(UI_EV_TAP, 0, 0, 60, 300);                       // CAL HF BANDS
  sim_part = CAL_OPEN; draw_now_name = "69-pass-measuring";
  ev(UI_EV_PUSH, 0, 0, 0, 0);                         // OPEN on all ten
  draw_now_name = NULL;
  if (sim_raw_sweeps != 10) { printf("  FAIL the OPEN took %d sweeps, not 10\n", sim_raw_sweeps); fails++; }
  shot("69a-pass-short");
  ev(UI_EV_PUSH, 0, 0, 0, 0);                         // still the OPEN on: wrong at the first band
  shot("69b-pass-wrong-part");
  sim_part = CAL_SHORT; ev(UI_EV_PUSH, 0, 0, 0, 0);   // TRY AGAIN with the SHORT
  sim_part = CAL_LOAD;  ev(UI_EV_PUSH, 0, 0, 0, 0);   // LOAD on all ten: worked out and saved
  shot("69c-pass-done");
  {
    int own = 0;
    for (int i = 0; i < band_count; i++) {
      if (band_table[i].group != BAND_HF) continue;
      uint32_t a, z; band_sweep(&band_table[i], &a, &z);
      own += caldata_find(a, z, true) >= 0;
    }
    if (own != 10) { printf("  FAIL %d of 10 HF bands calibrated after the pass\n", own); fails++; }
  }
  ev(UI_EV_PUSH, 0, 0, 0, 0);                         // DONE: the scan runs
  shot("69d-scan-after-pass");
  for (int k = 0; k < 10; k++) sweep_efhw();
  shot("69e-scan-all-calibrated");                    // no "no cal"
  ev(UI_EV_HOLD, 0, 0, 0, 0);                         // the menu
  band_again();                                       // 15m, its own calibration now: CAL OK
  sweep_efhw();
  shot("70-main-15m-own-cal");

  // Settings: every row, the themes on the main screen, 75 ohm, About
  set_band("20m"); sweep_antenna(14.12e6, 44, 20);
  ev(UI_EV_HOLD, 0, 0, 0, 0);                         // up to the menu
  ev(UI_EV_STEP, -1, 2, 0, 0); ev(UI_EV_PUSH, 0, 0, 0, 0);    // up past Help to Settings
  shot("80-settings");
  ev(UI_EV_PUSH, 0, 0, 0, 0);                         // Theme: Daylight
  shot("81-settings-daylight");
  ev(UI_EV_HOLD, 0, 0, 0, 0);                         // the menu
  shot("81b-menu-daylight");
  ev(UI_EV_HOLD, 0, 0, 0, 0);                         // the root: stays
  band_again();                                       // 20m
  sweep_antenna(14.12e6, 44, 20);
  shot("82-main-daylight");
  ev(UI_EV_TAP, 0, 0, 120, 300);                      // CAL, in Daylight
  shot("83-cal-daylight");
  ev(UI_EV_HOLD, 0, 0, 0, 0);
  sweep_constant(0.01, 0.005); sim_cal_status = 0;    // flat, no cal: the amber badge and FLAT
  shot("84-main-daylight-no-cal");
  set_band("20m"); sweep_antenna(14.12e6, 44, 20);
  ev(UI_EV_HOLD, 0, 0, 0, 0); ev(UI_EV_STEP, -1, 2, 0, 0); ev(UI_EV_PUSH, 0, 0, 0, 0);
  ev(UI_EV_TAP, 0, 0, 120, 50);                       // Theme: Night red
  ev(UI_EV_HOLD, 0, 0, 0, 0); band_again(); sweep_antenna(14.12e6, 44, 20);
  shot("85-main-night-red");
  ev(UI_EV_HOLD, 0, 0, 0, 0); ev(UI_EV_STEP, -1, 2, 0, 0); ev(UI_EV_PUSH, 0, 0, 0, 0);
  shot("86-settings-night-red");
  ev(UI_EV_TAP, 0, 0, 120, 50);                       // Theme: back to Dark
  ev(UI_EV_TAP, 0, 0, 120, 86);                       // Impedance: 75 ohm
  ev(UI_EV_TAP, 0, 0, 120, 158);                      // Generator chip: its page
  shot("87a-chip-from-settings");
  ev(UI_EV_TAP, 0, 0, 120, 170);                      // MS5351: saved, back to Settings
  ev(UI_EV_TAP, 0, 0, 120, 194);                      // Jog: Up = next
  ev(UI_EV_TAP, 0, 0, 120, 230);                      // Screen: Flipped
  if (!VNA_MODE(VNA_MODE_FLIP_DISPLAY)) { printf("  FAIL screen not flipped\n"); fails++; }
  shot("87-settings-changed");
  ev(UI_EV_TAP, 0, 0, 120, 266);                      // Touch calibration
  if (touch_cals != 1) { printf("  FAIL touch calibration did not run\n"); fails++; }
  ev(UI_EV_TAP, 0, 0, 120, 302);                      // About
  shot("88-about");
  ev(UI_EV_HOLD, 0, 0, 0, 0); ev(UI_EV_HOLD, 0, 0, 0, 0); band_again();
  sweep_antenna(14.12e6, 75, 20);                     // a 75 ohm antenna, at 75 ohm
  shot("89-main-75-ohm");
  if (config_saves != 8) { printf("  FAIL %d config saves, not 8\n", config_saves); fails++; }
  config._ui_flags = 0;
  config._vna_mode &= ~(1 << VNA_MODE_FLIP_DISPLAY);

  // SWR screen: Compact, the readout and a taller chart, no details
  ev(UI_EV_HOLD, 0, 0, 0, 0); ev(UI_EV_STEP, -1, 2, 0, 0); ev(UI_EV_PUSH, 0, 0, 0, 0);   // Settings
  ev(UI_EV_TAP, 0, 0, 120, 122);                      // SWR screen: Compact
  shot("89a-settings-compact");
  if (!(config._ui_flags & 8)) { printf("  FAIL SWR screen not Compact\n"); fails++; }
  ev(UI_EV_HOLD, 0, 0, 0, 0); band_again(); sweep_antenna(14.12e6, 44, 20);
  shot("89b-main-compact");
  ev(UI_EV_STEP, 1, 3, 0, 0); ev(UI_EV_STEP, 1, 3, 0, 0); ev(UI_EV_STEP, 1, 3, 0, 0);
  shot("89c-main-compact-marker");
  ev(UI_EV_PUSH, 0, 0, 0, 0);
  sweep_antenna(13.93e6, 44, 20);
  shot("89d-main-compact-dip-below-band");
  sweep_antenna(14.40e6, 44, 20);                     // too short: dip above the band, top right
  shot("89e-main-compact-dip-above-band");
  sweep_antenna(13.60e6, 30, 25);                     // dip below the sweep
  shot("89f-main-compact-dip-below-sweep");
  sweep_antenna(14.60e6, 44, 20);                     // dip above the sweep, top right
  shot("89g-main-compact-dip-above-sweep");
  sweep_constant(0.999, 0.0);                         // nothing connected: said in a chart corner
  shot("89h-main-compact-nothing-connected");
  config._ui_flags = 0;

  // First boot: welcome, touch calibration, a missed check, again, the chip
  screen_init(true);
  shot("90-first-boot-welcome");
  touch_shots[0] = "91-touch-target-1"; touch_shots[1] = "92-touch-target-2";
  ev(UI_EV_TAP, 0, 0, 30, 30);                        // anywhere: start
  touch_shots[0] = touch_shots[1] = NULL;
  shot("93-touch-check");
  ev(UI_EV_TAP, 0, 0, 160, 240);                      // 56 px off
  shot("94-touch-check-missed");
  ev(UI_EV_TAP, 0, 0, 10, 10);                        // calibrate again
  ev(UI_EV_TAP, 0, 0, 125, 196);                      // on target
  shot("95-generator-chip");                          // CHECK FOR ME highlighted
  ev(UI_EV_PUSH, 0, 0, 0, 0);                         // the check
  shot("96-generator-check-si5351");                  // runs cleanly with Si5351
  ev(UI_EV_PUSH, 0, 0, 0, 0);                         // USE Si5351: saved
  shot("97-first-boot-calibrate-offer");              // CALIBRATE ALL highlighted
  ev(UI_EV_PUSH, 0, 0, 0, 0);                         // every band in one pass
  shot("97b-first-boot-pass-every-band");
  ev(UI_EV_HOLD, 0, 0, 0, 0);                         // back: the menu
  shot("97c-first-boot-later-menu");
  // The check on an MS5351 board: the Si5351 and MS5351 plans both run, the
  // SWC5351's doesn't: the MS5351, the most demanding that runs
  sim_chip = 1;
  ev(UI_EV_HOLD, 0, 0, 0, 0); ev(UI_EV_STEP, -1, 2, 0, 0); ev(UI_EV_PUSH, 0, 0, 0, 0);   // Settings
  ev(UI_EV_TAP, 0, 0, 120, 175); ev(UI_EV_TAP, 0, 0, 120, 300);                      // chip, CHECK
  shot("97a-generator-check-ms5351");
  if (config._band_mode != 0) { printf("  FAIL the check changed the chip before USE\n"); fails++; }
  ev(UI_EV_HOLD, 0, 0, 0, 0); ev(UI_EV_HOLD, 0, 0, 0, 0); ev(UI_EV_HOLD, 0, 0, 0, 0);
  sim_chip = 0;
  if (config._band_mode != 0) { printf("  FAIL generator chip not set\n"); fails++; }
  // Skipped with the jog at the first target: straight to the chip
  screen_init(true); touch_skip = true;
  ev(UI_EV_TAP, 0, 0, 30, 30);
  touch_skip = false;
  shot("98-first-boot-skipped-touch");

  // Help: every page from Menu, Help, each checked to fit; the ? on a title bar
  {
    extern int help_bottom;
    static const char *const page[] = {"100-help-main", "101-help-menu", "102-help-band",
                                       "103-help-cal", "103a-help-tune", "104-help-scan", "105-help-settings"};
    screen_init(false);                               // a normal start: the menu
    ev(UI_EV_HOLD, 0, 0, 0, 0); ev(UI_EV_STEP, -1, 1, 0, 0); ev(UI_EV_PUSH, 0, 0, 0, 0);   // Help
    shot("099-help-index");
    for (int k = 0; k < 7; k++) {
      ev(UI_EV_TAP, 0, 0, 120, 32 + 41 * k + 20);
      shot(page[k]);
      if (help_bottom > DT_H - 4) { printf("  FAIL %s runs off the screen (to %d)\n", page[k], help_bottom); fails++; }
      ev(UI_EV_HOLD, 0, 0, 0, 0);
    }
    ev(UI_EV_HOLD, 0, 0, 0, 0);                       // the menu
    menu_tap(M_BAND);
    ev(UI_EV_TAP, 0, 0, 228, 12);                     // ?
    shot("106-help-from-band-picker");
    ev(UI_EV_HOLD, 0, 0, 0, 0);                       // back to the picker
    shot("107-back-to-band-picker");
    ev(UI_EV_HOLD, 0, 0, 0, 0);                       // the menu

    // Mid-scan: help pauses the scan, back resumes it where it was
    set_band("20m");
    double was_start = f_start;
    ev(UI_EV_STEP, 1, 1, 0, 0); ev(UI_EV_PUSH, 0, 0, 0, 0);   // from Band to All-HF scan
    for (int k = 0; k < 3; k++) sweep_efhw();         // 160m, 80m, 60m in; 40m sweeping
    double mid_start = f_start;
    ev(UI_EV_TAP, 0, 0, 228, 12);                     // ?
    sweep_efhw(); sweep_efhw();                       // sweeps go on while help is on show
    if (f_start != mid_start) { printf("  FAIL the scan moved on while help was on show\n"); fails++; }
    ev(UI_EV_HOLD, 0, 0, 0, 0);                       // back to the scan
    shot("108-scan-after-help");
    for (int k = 0; k < 7; k++) sweep_efhw();         // 40m to 10m
    shot("109-scan-done-after-help");
    if (f_start != was_start) { printf("  FAIL the scan did not finish and restore the range\n"); fails++; }
    ev(UI_EV_HOLD, 0, 0, 0, 0);                       // the menu

    // Mid-calibration: help on the wrong-part warning, back to the same step
    band_again();                                     // 20m
    sweep_antenna(14.12e6, 44, 20);
    ev(UI_EV_TAP, 0, 0, 120, 300);                    // CAL
    sim_part = CAL_OPEN; ev(UI_EV_PUSH, 0, 0, 0, 0);  // OPEN
    ev(UI_EV_PUSH, 0, 0, 0, 0);                       // the OPEN again on the SHORT step: wrong part
    ev(UI_EV_TAP, 0, 0, 228, 12);                     // ?
    shot("110-help-mid-calibration");
    ev(UI_EV_HOLD, 0, 0, 0, 0);
    shot("111-cal-wrong-part-after-help");            // still "Reads like an OPEN"
    sim_part = CAL_SHORT; ev(UI_EV_PUSH, 0, 0, 0, 0); // TRY AGAIN, the SHORT on
    shot("112-cal-load-after-help");
    ev(UI_EV_HOLD, 0, 0, 0, 0);                       // stop
  }

  // Tune: 20m's centre, a dipole resonant a little low; jog towards it
  {
    screen_init(false);
    set_band("20m"); sweep_antenna(14.12e6, 44, 20);
    menu_tap(M_TUNE);                                 // Tune: pick a band
    shot("119-tune-pick-a-band");                     // HF highlighted
    ev(UI_EV_PUSH, 0, 0, 0, 0);                       // HF
    shot("119a-tune-hf-bands");                       // 20m highlighted
    ev(UI_EV_PUSH, 0, 0, 0, 0);                       // 20m
    shot("120-tune-finding-the-dip");
    ev(UI_EV_STEP, 1, 1, 0, 0); ev(UI_EV_PUSH, 0, 0, 0, 0);   // ignored while finding
    ev(UI_EV_TAP, 0, 0, 228, 12);                     // ? while finding
    shot("120a-help-while-finding");
    sweep_antenna(14.12e6, 44, 20);                   // a sweep on help: not taken for the dip
    ev(UI_EV_HOLD, 0, 0, 0, 0);                       // back to Tune, still finding
    if (f_start == f_stop) { printf("  FAIL Tune took a sweep while help was on show\n"); fails++; }
    ev(UI_EV_HOLD, 0, 0, 0, 0);                       // back out while finding: the picker
    shot("120b-back-while-finding");
    if (f_start != 13895000 || f_stop != 14455000 || sim_sweep_points != 101) {
      printf("  FAIL backing out while finding left the sweep at %.0f-%.0f, %d points\n", f_start, f_stop, sim_sweep_points); fails++; }
    ev(UI_EV_PUSH, 0, 0, 0, 0);                       // 20m again

    sweep_antenna(14.12e6, 44, 20);                   // the band: the dip at 14.120
    if (fabs(f_start - 14.12e6) > 6e3 || f_stop != f_start) {          // within one sweep step (5.6 kHz)
      printf("  FAIL Tune did not start at the dip (%.0f)\n", f_start); fails++; }
    sweep_antenna(14.12e6, 44, 20);                   // the first reading there
    shot("121-tune-at-the-dip");
    for (int k = 0; k < 5; k++) { ev(UI_EV_STEP, 1, 1, 0, 0); sweep_antenna(14.12e6, 44, 20); }   // up 50 kHz
    ev(UI_EV_STEP, 1, 1, 0, 0);                       // a step, before its reading is in
    shot("121a-tune-reading-dimmed");                 // the last frequency's numbers, dimmed
    sweep_antenna(14.12e6, 44, 20);
    ev(UI_EV_STEP, -1, 1, 0, 0); sweep_antenna(14.12e6, 44, 20);   // and back
    shot("122-tune-14160");                           // 14.120 first, then whole 10 kHz
    if (f_start != 14160000) { printf("  FAIL 10 kHz steps from 14.119 went to %.0f, not 14.160\n", f_start); fails++; }
    ev(UI_EV_PUSH, 0, 0, 0, 0);                       // step 100 kHz: no move
    if (f_start != 14160000) { printf("  FAIL changing the step moved the frequency\n"); fails++; }
    ev(UI_EV_TAP, 0, 0, 200, 300); sweep_antenna(14.12e6, 44, 20);   // +: 14.200, a whole 100 kHz; worse, the tick stays at the dip
    if (f_start != 14200000) { printf("  FAIL + with 100 kHz from 14.160 went to %.0f, not 14.200\n", f_start); fails++; }
    shot("123-tune-best-tick");
    for (int k = 0; k < 9; k++) ev(UI_EV_TAP, 0, 0, 200, 300);       // up to the edge of the sweep
    sweep_antenna(14.12e6, 44, 20);
    shot("124-tune-at-the-edge");                     // 14.455, no further
    if (f_start != 14455000) { printf("  FAIL Tune left its sweep (%.0f)\n", f_start); fails++; }
    ev(UI_EV_HOLD, 0, 0, 0, 0);                       // the picker: 2m, to check the readout
    ev(UI_EV_HOLD, 0, 0, 0, 0); ev(UI_EV_STEP, 1, 1, 0, 0); ev(UI_EV_PUSH, 0, 0, 0, 0);   // VHF
    ev(UI_EV_STEP, 1, 1, 0, 0); ev(UI_EV_PUSH, 0, 0, 0, 0);                             // 2m
    sweep_antenna(146.2e6, 50, 12); sweep_antenna(146.2e6, 50, 12);
    ev(UI_EV_PUSH, 0, 0, 0, 0); ev(UI_EV_PUSH, 0, 0, 0, 0);                             // step 1 kHz
    ev(UI_EV_STEP, 1, 1, 0, 0); sweep_antenna(146.2e6, 50, 12);
    shot("124a-tune-2m-1khz");                        // 146.xxx, every kHz shown
    ev(UI_EV_HOLD, 0, 0, 0, 0); ev(UI_EV_HOLD, 0, 0, 0, 0); ev(UI_EV_STEP, -1, 1, 0, 0); ev(UI_EV_PUSH, 0, 0, 0, 0);
    ev(UI_EV_STEP, 1, 5, 0, 0); ev(UI_EV_PUSH, 0, 0, 0, 0);                             // back to 20m
    sweep_antenna(14.12e6, 44, 20); sweep_antenna(14.12e6, 44, 20);
    ev(UI_EV_TAP, 0, 0, 228, 12);                     // ?
    shot("125-help-tune");
    ev(UI_EV_HOLD, 0, 0, 0, 0); ev(UI_EV_HOLD, 0, 0, 0, 0);          // back to Tune, then the picker
    shot("126-picker-after-tune");                    // 20m highlighted, to tune again
    if (f_start != 13895000 || f_stop != 14455000 || sim_sweep_points != 101) {
      printf("  FAIL Tune did not put the sweep back\n"); fails++; }
    ev(UI_EV_HOLD, 0, 0, 0, 0); ev(UI_EV_HOLD, 0, 0, 0, 0);          // groups, the menu
    shot("127-menu-after-tune");                      // Tune highlighted
  }

  // Calibrate (#43): the hub, one band, and every band in one pass
  {
    screen_init(false);
    menu_tap(M_CAL);
    shot("130-cal-hub");                              // counts per group
    ev(UI_EV_TAP, 0, 0, 120, 32 + 44 * 5 + 22);       // One band...
    shot("131-cal-pick-a-band");
    ev(UI_EV_PUSH, 0, 0, 0, 0); ev(UI_EV_PUSH, 0, 0, 0, 0);   // its group, the band highlighted
    shot("132-cal-one-band");                         // the wizard
    ev(UI_EV_HOLD, 0, 0, 0, 0);
    shot("133-cal-back-to-picker");
    ev(UI_EV_HOLD, 0, 0, 0, 0); ev(UI_EV_HOLD, 0, 0, 0, 0);   // groups, the hub
    ev(UI_EV_STEP, -1, 5, 0, 0); ev(UI_EV_PUSH, 0, 0, 0, 0);  // up to Every band
    shot("134-pass-every-band");                      // too few free slots: says so
    sim_raw_sweeps = 0;
    sim_part = CAL_OPEN;  ev(UI_EV_PUSH, 0, 0, 0, 0);
    sim_part = CAL_SHORT; ev(UI_EV_PUSH, 0, 0, 0, 0);
    sim_part = CAL_LOAD;  ev(UI_EV_PUSH, 0, 0, 0, 0);
    shot("135-pass-every-band-done");
    if (sim_raw_sweeps != 3 * 23) { printf("  FAIL every band took %d sweeps, not 69\n", sim_raw_sweeps); fails++; }
    if (sim_cal_count() < 23) { printf("  FAIL %d calibrations after every band, not 23 or more\n", sim_cal_count()); fails++; }
    ev(UI_EV_PUSH, 0, 0, 0, 0);                       // DONE: the hub
    shot("136-hub-all-calibrated");
    ev(UI_EV_HOLD, 0, 0, 0, 0);

    // A pass stopped after a part goes back to the range before with its
    // points, not the CAL_STORE_POINTS a part is measured at
    select_range(200000000, 210000000);               // no calibration covers it
    screen_init(false);
    menu_tap(M_CAL);
    ev(UI_EV_TAP, 0, 0, 120, 32 + 22);                // Every band
    sim_part = CAL_OPEN; ev(UI_EV_PUSH, 0, 0, 0, 0);  // the OPEN on every band
    ev(UI_EV_HOLD, 0, 0, 0, 0);                       // stop
    if (f_start != 200000000 || sim_sweep_points != SWEEP_POINTS_MAX) {
      printf("  FAIL after a stopped pass: %.0f Hz, %d points\n", f_start, sim_sweep_points); fails++;
    }
  }

  printf("%d frames in %s, %d failed checks\n", frames, out_dir, fails);
  return fails != 0;
}

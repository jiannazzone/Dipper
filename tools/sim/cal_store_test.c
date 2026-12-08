// Host test for cal_store.c (compact calibration slots in flash). Flash is
// simulated in memory.
//   make test
// or: cc -std=c11 -Wall -Wextra -I. -o /tmp/cal_store_test tools/sim/cal_store_test.c -lm && /tmp/cal_store_test
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <stddef.h>
#include <math.h>

//------------------------------------------------------------------------------
// Firmware stand-ins (nanovna.h, hardware.h)
//------------------------------------------------------------------------------
#define SWEEP_POINTS_MAX   101
#define CAL_TYPE_COUNT     3
#define PROPERTIES_MAGIC   0x44495050
#define NO_SAVE_SLOT       ((uint16_t)(-1))
#define CALSTAT_APPLY      (1 << 5)
#define FLASH_PAGESIZE     0x800
#define SAVEAREA_MAX       27
#define CAL_STORE_POINTS   51
#define CAL_SLOTS_PER_PAGE 3
#define SAVE_CAL_SIZE      (((SAVEAREA_MAX + CAL_SLOTS_PER_PAGE - 1) / CAL_SLOTS_PER_PAGE) * FLASH_PAGESIZE)
#define SPI_BUFFER_SIZE    2048
typedef uint16_t pixel_t;
typedef uint32_t freq_t;

typedef struct {                       // nanovna.h's layout
  uint32_t magic;
  freq_t   _frequency0, _frequency1, _cal_frequency0, _cal_frequency1, _var_freq;
  uint16_t _mode, _sweep_points;
  uint8_t  _power, _cal_power;
  uint16_t _cal_sweep_points, _cal_status;
  float    _electrical_delay;
  uint32_t _reserved[8];
  float    _cal_data[CAL_TYPE_COUNT][SWEEP_POINTS_MAX][2];
  uint32_t checksum;
} properties_t;

properties_t current_props;
uint16_t lastsaveid;
pixel_t spi_buffer[SPI_BUFFER_SIZE];

static uint8_t flash[SAVE_CAL_SIZE] __attribute__((aligned(4)));
#define CAL_AREA_ADDR ((uintptr_t)flash)
static int flash_writes;
static void flash_program_half_word_buffer(uint16_t *dst, uint16_t *data, uint16_t size) {
  uint8_t *d = (uint8_t *)dst;
  if (d < flash || d + size > flash + sizeof flash || (d - flash) % FLASH_PAGESIZE) {
    printf("FAIL flash write outside the slot area or not page aligned\n"); exit(1);
  }
  memset(d, 0xFF, (size + FLASH_PAGESIZE - 1) / FLASH_PAGESIZE * FLASH_PAGESIZE);   // page erase
  memcpy(d, data, size);
  flash_writes++;
}
static void lcd_bulk_finish(void) {}

static uint32_t checksum(const void *start, size_t len) {   // as data_storage.c
  const uint32_t *p = start;
  uint32_t value = 0;
  len = (len + 3) / 4;
  while (len-- > 0) value = ((value >> 31) | (value << 1)) + *p++;
  return value;
}

#include "cal_store.c"

//------------------------------------------------------------------------------
// Tests
//------------------------------------------------------------------------------
static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

// A smooth calibration like the H's, distinct per tag: Ed small, Es small,
// Er near 1, with phase turning across the range as a short line would
static float cal_value(int tag, int t, float x, int part) {   // x: 0..1 across the range
  static const float mag[CAL_TYPE_COUNT] = {0.02f, 0.06f, 0.93f};
  float ph = 0.3f * t + 0.05f * tag + 1.7f * x;
  return mag[t] * (1.0f + 0.1f * x) * (part ? sinf(ph) : cosf(ph));
}
static float saved[CAL_TYPE_COUNT][SWEEP_POINTS_MAX][2];
static void make_cal(int tag, int points) {
  memset(&current_props, 0, sizeof current_props);
  current_props._cal_frequency0 = 1000000u * tag;
  current_props._cal_frequency1 = 1000000u * tag + 500000u;
  current_props._frequency0 = current_props._cal_frequency0;
  current_props._frequency1 = current_props._cal_frequency1;
  current_props._sweep_points = SWEEP_POINTS_MAX;
  current_props._cal_sweep_points = points;
  current_props._cal_status = 0x20 | 0x1f;            // CALSTAT_APPLY | LOAD OPEN SHORT ES ER
  current_props._electrical_delay = 1e-10f * tag;
  for (int t = 0; t < CAL_TYPE_COUNT; t++)
    for (int i = 0; i < points; i++)
      for (int p = 0; p < 2; p++)
        current_props._cal_data[t][i][p] = saved[t][i][p] = cal_value(tag, t, (float)i / (points - 1), p);
  for (int i = 0; i < 8; i++) current_props._reserved[i] = 0xDEADBEEF;
}
// Recalled calibration of `tag`: settings back, 51 points matching the
// original within half precision (made from `points` points)
static float worst_rel;
static bool has_cal(int tag, int points) {
  const properties_t *p = &current_props;
  if (p->_cal_frequency0 != 1000000u * tag || p->_cal_frequency1 != 1000000u * tag + 500000u) return false;
  if (p->_cal_sweep_points != CAL_STORE_POINTS || p->_cal_status != (0x20 | 0x1f)) return false;
  if (p->_electrical_delay != 1e-10f * tag || p->_reserved[0] != 0) return false;
  for (int t = 0; t < CAL_TYPE_COUNT; t++)
    for (int k = 0; k < CAL_STORE_POINTS; k++)
      for (int q = 0; q < 2; q++) {
        float want = cal_resample(saved[t], points, k, q), got = p->_cal_data[t][k][q];
        float err = fabsf(got - want), lim = fabsf(want) / 2048.0f + 1e-7f;   // half: 11 significant bits
        if (fabsf(want) > 1e-3f && err / fabsf(want) > worst_rel) worst_rel = err / fabsf(want);
        if (err > lim) return false;
      }
  return true;
}
static int valid_mask(void) { int m = 0; for (int i = 0; i < SAVEAREA_MAX; i++) if (get_properties(i)) m |= 1 << i; return m; }

// S11 corrected with the full terms vs. the stored ones (interpolated back to
// 101 points as a sweep does), for a load of SWR 1.5 at every point
static double swr_error(void) {
  double worst = 0;
  for (int i = 0; i < SWEEP_POINTS_MAX; i++) {
    float x = (float)i / (SWEEP_POINTS_MAX - 1), pos = x * (CAL_STORE_POINTS - 1);
    int k = (int)pos; float f = pos - k;
    if (k >= CAL_STORE_POINTS - 1) { k = CAL_STORE_POINTS - 2; f = 1; }
    double a[2][3][2];                                 // [full, stored][term][re, im]
    for (int t = 0; t < 3; t++)
      for (int q = 0; q < 2; q++) {
        a[0][t][q] = saved[t][i][q];
        a[1][t][q] = current_props._cal_data[t][k][q] + f * (current_props._cal_data[t][k + 1][q] - current_props._cal_data[t][k][q]);
      }
    // Measured S11 of a 0.2 load through the full terms: m = Ed + Er g / (1 - Es g)
    double gr = 0.2 * cos(3 * x), gi = 0.2 * sin(3 * x);
    double dr = 1 - (a[0][1][0] * gr - a[0][1][1] * gi), di = -(a[0][1][0] * gi + a[0][1][1] * gr);
    double nr = a[0][2][0] * gr - a[0][2][1] * gi, ni = a[0][2][0] * gi + a[0][2][1] * gr, dd = dr * dr + di * di;
    double mr = a[0][0][0] + (nr * dr + ni * di) / dd, mi = a[0][0][1] + (ni * dr - nr * di) / dd;
    double s[2];
    for (int j = 0; j < 2; j++) {                      // apply_CH0_error_term()
      double sr = mr - a[j][0][0], si = mi - a[j][0][1];
      double er = a[j][2][0] + sr * a[j][1][0] - si * a[j][1][1], ei = a[j][2][1] + sr * a[j][1][1] + si * a[j][1][0];
      double sq = er * er + ei * ei, cr = (sr * er + si * ei) / sq, ci = (si * er - sr * ei) / sq;
      double g = sqrt(cr * cr + ci * ci);
      s[j] = (1 + g) / (1 - g);
    }
    if (fabs(s[1] - s[0]) > worst) worst = fabs(s[1] - s[0]);
  }
  return worst;
}

int main(void) {
  printf("record %zu B, %zu per page, %d slots in %d KB\n", sizeof(cal_rec_t), CAL_RECS_PER_PAGE, SAVEAREA_MAX, SAVE_CAL_SIZE / 1024);

  // Half floats: every finite half survives a round trip; floats round to nearest
  { int bad = 0;
    for (uint32_t h = 0; h < 0x10000; h++) {
      if (((h >> 10) & 0x1F) == 31) continue;
      if (float_to_half(half_to_float((uint16_t)h)) != h) bad++;
    }
    CHECK(bad == 0);
    CHECK(half_to_float(float_to_half(1.0f)) == 1.0f && half_to_float(float_to_half(-0.5f)) == -0.5f);
    CHECK(half_to_float(float_to_half(1e6f)) == 65504.0f);        // clamped to the largest half
    CHECK(fabsf(half_to_float(float_to_half(1e-6f)) - 1e-6f) < 6e-8f);   // subnormal
    CHECK(half_to_float(float_to_half(1e-9f)) == 0.0f);
    float x = 0.7312345f; CHECK(fabsf(half_to_float(float_to_half(x)) - x) <= x / 2048); }

  // Erased flash: nothing saved
  memset(flash, 0xFF, sizeof flash);
  CHECK(valid_mask() == 0 && caldata_last_saved() == -1);
  CHECK(caldata_recall(0) == 1 && lastsaveid == NO_SAVE_SLOT && get_properties(0) == NULL);

  // A 101-point calibration keeps every other point, exactly up to half precision
  make_cal(1, 101); CHECK(caldata_save(0) == 0 && lastsaveid == 0);
  memset(&current_props, 0, sizeof current_props);
  CHECK(caldata_recall(0) == 0 && lastsaveid == 0 && has_cal(1, 101));
  CHECK(caldata_last_saved() == 0);
  { double e = swr_error(); printf("SWR 1.5 load: largest SWR difference, stored vs full terms: %.5f\n", e); CHECK(e < 0.005); }

  // Three slots on one page: saving one leaves the others as they were
  make_cal(2, 101); caldata_save(1);
  make_cal(3, 101); caldata_save(2);
  make_cal(4, 101); caldata_save(1);                  // overwrite the middle one
  make_cal(1, 101); CHECK(caldata_recall(0) == 0 && has_cal(1, 101));
  make_cal(4, 101); CHECK(caldata_recall(1) == 0 && has_cal(4, 101));
  make_cal(3, 101); CHECK(caldata_recall(2) == 0 && has_cal(3, 101));
  CHECK(caldata_last_saved() == 1);
  CHECK(get_properties(2)->_cal_frequency0 == 3000000u);   // settings readable in place

  // Other point counts: 51 copied, 21 and 26 resampled linearly
  make_cal(5, 51); caldata_save(5); make_cal(5, 51); CHECK(caldata_recall(5) == 0 && has_cal(5, 51));
  make_cal(6, 21); caldata_save(6); make_cal(6, 21); CHECK(caldata_recall(6) == 0 && has_cal(6, 21));
  make_cal(7, 26); caldata_save(7); make_cal(7, 26); CHECK(caldata_recall(7) == 0 && has_cal(7, 26));

  // Every slot, to the last one
  for (int i = 0; i < SAVEAREA_MAX; i++) { make_cal(10 + i, 101); CHECK(caldata_save(i) == 0); }
  for (int i = 0; i < SAVEAREA_MAX; i++) { make_cal(10 + i, 101); CHECK(caldata_recall(i) == 0 && has_cal(10 + i, 101)); }
  CHECK(valid_mask() == (1 << SAVEAREA_MAX) - 1 && caldata_last_saved() == SAVEAREA_MAX - 1);
  CHECK(caldata_save(SAVEAREA_MAX) == -1 && caldata_recall(SAVEAREA_MAX) == 1);

  // The last saved is the newest, wherever it is
  make_cal(40, 101); caldata_save(3);
  CHECK(caldata_last_saved() == 3);

  // A damaged slot is refused; its page neighbours are not
  { cal_rec_t *r = (cal_rec_t *)cal_rec(4); r->cal[1][7][0] ^= 0x10;
    CHECK(caldata_recall(4) == 1 && get_properties(4) == NULL);
    make_cal(40, 101); CHECK(caldata_recall(3) == 0 && has_cal(40, 101));
    make_cal(15, 101); CHECK(caldata_recall(5) == 0 && has_cal(15, 101));
    CHECK(caldata_last_saved() == 3); }

  // A save keeps the slot's sweep settings but not _reserved, and recall clears _reserved
  make_cal(50, 101); caldata_save(8); memset(&current_props, 0xAA, sizeof current_props);
  CHECK(caldata_recall(8) == 0 && current_props._reserved[7] == 0);

  // Finding a band's calibration: exact range, else the narrowest that covers it
  memset(flash, 0xFF, sizeof flash);
  CHECK(caldata_find(4000000u, 4500000u, true) == -1 && caldata_find(4000000u, 4500000u, false) == -1);
  make_cal(4, 101); caldata_save(2);                                       // 4.0 to 4.5 MHz
  make_cal(9, 101); current_props._cal_frequency0 = 1500000u;              // "All HF", 1.5 to 30 MHz
  current_props._cal_frequency1 = 30000000u; caldata_save(5);
  make_cal(7, 101); current_props._cal_status = 0x1f; caldata_save(6);     // saved with calibration off
  CHECK(caldata_find(4000000u, 4500000u, true) == 2);
  CHECK(caldata_find(4100000u, 4200000u, true) == -1 && caldata_find(4100000u, 4200000u, false) == 2);
  CHECK(caldata_find(14000000u, 14350000u, false) == 5 && caldata_find(14000000u, 14350000u, true) == -1);
  CHECK(caldata_find(7000000u, 7500000u, true) == -1 && caldata_find(7100000u, 7200000u, false) == 5);
  CHECK(caldata_find(1000000u, 31000000u, false) == -1);

  // Where a new calibration goes: its range's slot, else an empty one, else the oldest
  CHECK(caldata_slot_for(4000000u, 4500000u) == 2);            // 4.0 to 4.5 MHz is in slot 2
  CHECK(caldata_slot_for(1500000u, 30000000u) == 5);           // All HF, slot 5
  CHECK(caldata_slot_for(7000000u, 7300000u) == 0);            // new range: the first empty slot
  for (int i = 0; i < SAVEAREA_MAX; i++) { make_cal(10 + i, 101); caldata_save(i); }
  make_cal(60, 101); caldata_save(0);                          // slot 0 is now the newest
  CHECK(caldata_slot_for(7000000u, 7300000u) == 1);            // full: the oldest, slot 1
  CHECK(caldata_slot_for(1000000u * 12, 1000000u * 12 + 500000u) == 2);   // tag 12 is in slot 2

  // Staging (#43): raw readings wait in a slot that never counts as a calibration
  {
    memset(flash, 0xFF, sizeof flash);
    float raw[CAL_STORE_POINTS][2], back[CAL_STORE_POINTS][2];
    for (int k = 0; k < CAL_STORE_POINTS; k++) { raw[k][0] = 0.9f - 0.001f * k; raw[k][1] = 0.01f * k; }
    make_cal(4, 101); caldata_save(1);                                        // a real calibration in slot 1
    CHECK(caldata_stage(3, 14000000u, 14350000u, 1, (const float (*)[2])raw) == 0);   // OPEN
    CHECK(get_properties(3) == NULL && caldata_find(14000000u, 14350000u, false) == -1);  // not a calibration
    CHECK(caldata_staged(3, 14000000u, 14350000u, 1, back) == 0 && fabsf(back[10][0] - raw[10][0]) < 1e-3f);
    CHECK(caldata_staged(3, 7000000u, 7300000u, 1, back) == -1);              // another range: nothing
    for (int k = 0; k < CAL_STORE_POINTS; k++) raw[k][0] = -raw[k][0];
    caldata_stage(3, 14000000u, 14350000u, 2, (const float (*)[2])raw);       // SHORT: the OPEN stays
    CHECK(caldata_staged(3, 14000000u, 14350000u, 1, back) == 0 && back[10][0] > 0.8f);
    CHECK(caldata_staged(3, 14000000u, 14350000u, 2, back) == 0 && back[10][0] < -0.8f);
    caldata_stage(3, 7000000u, 7300000u, 1, (const float (*)[2])raw);         // a new range starts afresh
    CHECK(caldata_staged(3, 7000000u, 7300000u, 2, back) == 0 && back[10][0] == 0.0f);
    CHECK(caldata_slot_free(0) == 0 && caldata_slot_free(1u << 0) == 2 && caldata_slot_free((1u << 0) | (1u << 2)) == 3);
    make_cal(5, 101); caldata_save(0);
    CHECK(caldata_slot_oldest(0) == 1 && caldata_slot_oldest(1u << 1) == 0);
    caldata_erase(1);
    CHECK(get_properties(1) == NULL && get_properties(0) != NULL);
  }

  // What staging the raw readings as half floats costs: error terms worked
  // out from rounded raw readings (then rounded again to store them) against
  // from exact ones, for an SWR 1.5 load, as main.c's eterm_* do
  {
    double worst = 0;
    for (int k = 0; k < CAL_STORE_POINTS; k++) {
      double x = (double)k / (CAL_STORE_POINTS - 1);
      double edr = 0.05 + 0.03 * x, edi = -0.02 + 0.04 * x;                  // directivity
      double esr = 0.08 - 0.05 * x, esi = 0.03 * x;                          // source match
      double err = 0.9 * cos(2.4 * x), eri = -0.9 * sin(2.4 * x);            // tracking, turning with delay
      // Raw reading of an ideal G: Ed + Er G / (1 - Es G)
      #define RAW(g, out) do { double dr = 1 - esr * (g), di = -esi * (g), nr = err * (g), ni = eri * (g), dd = dr * dr + di * di; \
        out[0] = edr + (nr * dr + ni * di) / dd; out[1] = edi + (ni * dr - nr * di) / dd; } while (0)
      double o[2], sh[2], ld[2], dut[2];
      RAW(1.0, o); RAW(-1.0, sh); RAW(0.0, ld); RAW(0.2, dut);                // the DUT: G 0.2, SWR 1.5
      double swr[2];
      for (int pass = 0; pass < 2; pass++) {
        double O[2], S[2], L[2];
        for (int p = 0; p < 2; p++) {
          O[p] = pass ? half_to_float(float_to_half((float)o[p]))  : o[p];
          S[p] = pass ? half_to_float(float_to_half((float)sh[p])) : sh[p];
          L[p] = pass ? half_to_float(float_to_half((float)ld[p])) : ld[p];
        }
        double ed[2] = {L[0], L[1]};
        double or_ = O[0] - ed[0], oi = O[1] - ed[1], sr = S[0] - ed[0], si = S[1] - ed[1];
        double nr = sr + or_, ni = si + oi, dr = or_ - sr, di = oi - si, d = dr * dr + di * di;
        double es[2] = {(nr * dr + ni * di) / d, (ni * dr - nr * di) / d};           // Es = (S' + O') / (O' - S')
        double a1 = 1 + es[0], a2 = es[1];
        double er[2] = {-(a1 * sr - a2 * si), -(a1 * si + a2 * sr)};                 // Er = -(1 + Es) S'
        for (int p = 0; p < 2; p++) {                                                // stored: half floats
          ed[p] = half_to_float(float_to_half((float)ed[p]));
          es[p] = half_to_float(float_to_half((float)es[p]));
          er[p] = half_to_float(float_to_half((float)er[p]));
        }
        double mr = dut[0] - ed[0], mi = dut[1] - ed[1];                             // G = M' / (Er + Es M')
        double qr = er[0] + mr * es[0] - mi * es[1], qi = er[1] + mr * es[1] + mi * es[0], q = qr * qr + qi * qi;
        double gr = (mr * qr + mi * qi) / q, gi = (mi * qr - mr * qi) / q, g = sqrt(gr * gr + gi * gi);
        swr[pass] = (1 + g) / (1 - g);
      }
      double e = fabs(swr[1] - swr[0]);
      if (e > worst) worst = e;
    }
    printf("staged raw readings, SWR 1.5 load: largest SWR difference from exact: %.5f\n", worst);
    CHECK(worst < 0.002);
  }

  printf("largest relative error in a stored term: %.6f\n", worst_rel);
  printf(fails ? "%d FAILED\n" : "all passed\n", fails);
  return fails != 0;
}

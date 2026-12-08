// Host test for cal_check.c (the calibration wizard's wrong-part detection),
// on synthetic raw measurements: an ideal part, seen through connector delay,
// loss and the bridge's directivity error.
//   make test
#include <stdio.h>
#include <math.h>
#include "cal_check.h"

#define PI 3.14159265358979

float vna_sqrtf(float x) { return sqrtf(x); }

#define N 101
static float raw[3][N][2];                  // as CAL_LOAD, CAL_OPEN, CAL_SHORT

// The part's ideal reflection g, delayed tau seconds each way, times loss,
// plus a directivity error of 0.08
static void measure(int slot, double g, double f0, double f1, double tau, double loss) {
  for (int i = 0; i < N; i++) {
    double f = f0 + (f1 - f0) * i / (N - 1), ph = -2 * PI * f * 2 * tau;
    raw[slot][i][0] = (float)(g * loss * cos(ph) + 0.08);
    raw[slot][i][1] = (float)(g * loss * sin(ph) + 0.02);
  }
}

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static const char *name(int r) { return r == 0 ? "LOAD" : r == 1 ? "OPEN" : r == 2 ? "SHORT" : "unknown"; }

// Each part in each step, over one range: what the wizard would say
static void range(const char *what, double f0, double f1, double tau, double loss, int open_alone, int short_alone) {
  enum { L, O, S };
  double ideal[3] = {0.0, 1.0, -1.0};
  for (int part = 0; part < 3; part++) {
    measure(part, ideal[part], f0, f1, tau, loss);
    // As the first step (OPEN): nothing to compare with
    int alone = cal_reads_as((const float (*)[2])raw[part], N, NULL, (uint32_t)f0);
    int expect = part == L ? L : part == O ? open_alone : short_alone;
    if (alone != expect) printf("  %s: %s alone reads as %s\n", what, name(part), name(alone));
    CHECK(alone == expect);
  }
  // Later steps, against the OPEN: every part tells, at any frequency
  measure(O, 1.0, f0, f1, tau, loss);
  for (int part = 0; part < 3; part++) {
    float d[N][2];
    for (int i = 0; i < N; i++) {
      double f = f0 + (f1 - f0) * i / (N - 1), ph = -2 * PI * f * 2 * tau;
      d[i][0] = (float)(ideal[part] * loss * cos(ph) + 0.08);
      d[i][1] = (float)(ideal[part] * loss * sin(ph) + 0.02);
    }
    int r = cal_reads_as((const float (*)[2])d, N, (const float (*)[2])raw[O], (uint32_t)f0);
    if (r != part) printf("  %s: %s against the OPEN reads as %s\n", what, name(part), name(r));
    CHECK(r == part);
  }
}

int main(void) {
  // HF and 6 m: the raw phase is near the ideal, so the first step tells too
  range("40m",   6.91e6,   7.39e6,  100e-12, 0.95, 1, 2);
  range("20m",  13.895e6, 14.455e6, 100e-12, 0.95, 1, 2);
  range("6m",   48.8e6,   55.2e6,   100e-12, 0.90, 1, 2);
  // UHF: delay turns the phase, so alone an OPEN or SHORT can't be told
  range("70cm", 411e6,    459e6,    300e-12, 0.85, -1, -1);
  range("23cm", 1222e6,   1318e6,   300e-12, 0.70, -1, -1);
  printf(fails ? "%d FAILED\n" : "cal_check: all passed\n", fails);
  return fails != 0;
}

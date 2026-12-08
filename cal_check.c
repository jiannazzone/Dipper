/*
 * Wrong-part detection for the calibration wizard, see cal_check.h.
 *
 * GPL v3 or later, same as NanoVNA-D.
 */
#include <stddef.h>
#include "cal_check.h"

float vna_sqrtf(float x);

static float mag(const float g[2]) { return vna_sqrtf(g[0] * g[0] + g[1] * g[1]); }

int cal_reads_as(const float (*d)[2], int n, const float (*open)[2], uint32_t f0) {
  if (n < 1) return CAL_READS_UNKNOWN;
  float m = 0.0f;
  for (int i = 0; i < n; i++) m += mag(d[i]);
  m /= n;

  if (open) {
    float om = 0.0f, corr = 0.0f;
    for (int i = 0; i < n; i++) {
      float a = mag(d[i]), b = mag(open[i]);
      om += b;
      if (a > 1e-6f && b > 1e-6f)                  // cos of the angle between them
        corr += (d[i][0] * open[i][0] + d[i][1] * open[i][1]) / (a * b);
    }
    om /= n; corr /= n;
    if (m < 0.5f * om) return CAL_READS_LOAD;
    if (corr > 0.5f) return CAL_READS_OPEN;
    if (corr < -0.5f) return CAL_READS_SHORT;
    return CAL_READS_UNKNOWN;
  }

  if (m < 0.25f) return CAL_READS_LOAD;
  if (f0 < 100000000u) {
    float a = mag(d[0]);
    if (a > 1e-6f) {
      float c = d[0][0] / a;                         // cos of its phase
      if (c > 0.5f) return CAL_READS_OPEN;
      if (c < -0.5f) return CAL_READS_SHORT;
    }
  }
  return CAL_READS_UNKNOWN;
}

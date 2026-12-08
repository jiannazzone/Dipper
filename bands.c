/*
 * Dipper's band table, see bands.h. Edit the bands here.
 *
 * GPL v3 or later, same as NanoVNA-D.
 */
#include <stddef.h>
#include "bands.h"

#define MHZ(f) ((uint32_t)((f) * 1e6 + 0.5))

const band_t band_table[] = {
  // Ham bands, widest edges in any IARU region
  {"160m",     MHZ(1.8),     MHZ(2.0),     BAND_HF},
  {"80m",      MHZ(3.5),     MHZ(4.0),     BAND_HF},
  {"60m",      MHZ(5.3305),  MHZ(5.4065),  BAND_HF},
  {"40m",      MHZ(7.0),     MHZ(7.3),     BAND_HF},
  {"30m",      MHZ(10.1),    MHZ(10.15),   BAND_HF},
  {"20m",      MHZ(14.0),    MHZ(14.35),   BAND_HF},
  {"17m",      MHZ(18.068),  MHZ(18.168),  BAND_HF},
  {"15m",      MHZ(21.0),    MHZ(21.45),   BAND_HF},
  {"12m",      MHZ(24.89),   MHZ(24.99),   BAND_HF},
  {"10m",      MHZ(28.0),    MHZ(29.7),    BAND_HF},
  {"6m",       MHZ(50.0),    MHZ(54.0),    BAND_VHF},
  {"2m",       MHZ(144.0),   MHZ(148.0),   BAND_VHF},
  {"1.25m",    MHZ(222.0),   MHZ(225.0),   BAND_VHF},
  {"70cm",     MHZ(420.0),   MHZ(450.0),   BAND_UHF},
  {"33cm",     MHZ(902.0),   MHZ(928.0),   BAND_UHF},
  {"23cm",     MHZ(1240.0),  MHZ(1300.0),  BAND_UHF},
  // Services (MURS and GMRS / FRS are US only)
  {"MURS",     MHZ(151.82),  MHZ(154.6),   BAND_VHF},
  {"Marine",   MHZ(156.0),   MHZ(162.025), BAND_VHF},
  {"Airband",  MHZ(118.0),   MHZ(137.0),   BAND_VHF},
  {"GMRS/FRS", MHZ(462.55),  MHZ(467.725), BAND_UHF},
  {"CB",       MHZ(26.965),  MHZ(27.405),  BAND_OTHER},
  {"LoRa 433", MHZ(433.05),  MHZ(434.79),  BAND_OTHER},
  {"LoRa 868", MHZ(863.0),   MHZ(870.0),   BAND_OTHER},
  {"LoRa 915", MHZ(902.0),   MHZ(928.0),   BAND_OTHER},
};
const int band_count = sizeof band_table / sizeof band_table[0];

void band_sweep(const band_t *b, uint32_t *start, uint32_t *stop) {
  uint32_t w = b->hi - b->lo, m = w / 10 * 3;
  if (m < b->lo / 250) m = b->lo / 250;
  *start = b->lo - m;
  *stop  = b->hi + m;
}

const band_t *band_of_sweep(uint32_t start, uint32_t stop) {
  for (int i = 0; i < band_count; i++) {
    const band_t *b = &band_table[i];
    if (b->lo >= start && b->hi <= stop && (b->hi - b->lo) * 4 >= stop - start)
      return b;
  }
  return NULL;
}

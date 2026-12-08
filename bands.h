/*
 * Dipper's band table: the ranges the band picker offers (#14) and the main
 * screen names. One table for everyone (doc/ui-plan.md, Decisions 1): ham
 * bands use the widest edges any IARU region allocates, services their usual
 * allocation.
 *
 * GPL v3 or later, same as NanoVNA-D.
 */
#pragma once
#include <stdint.h>

enum { BAND_HF, BAND_VHF, BAND_UHF, BAND_OTHER };

typedef struct {
  const char *name;
  uint32_t lo, hi;              // band edges, Hz
  uint8_t group;                // BAND_HF ...
} band_t;

// The "All HF" calibration's range: HF bands without their own use it, and
// so does All-HF scan (doc/ui-plan.md, Decisions 2)
#define ALL_HF_START  1500000u
#define ALL_HF_STOP  31000000u                 // 10 m's sweep runs to 30.21 MHz

extern const band_t band_table[];
extern const int band_count;

// The sweep for a band: its edges plus 30 % of its width either side (at
// least 0.4 % of the frequency, so narrow bands still show a dip off the edge)
void band_sweep(const band_t *b, uint32_t *start, uint32_t *stop);
// The band a sweep shows: one that lies inside it and fills at least a quarter
// of it. NULL for a custom range.
const band_t *band_of_sweep(uint32_t start, uint32_t stop);

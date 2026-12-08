/*
 * Wrong-part detection for the calibration wizard (#16): what a raw
 * (uncalibrated) port 1 measurement reads like.
 *
 * GPL v3 or later, same as NanoVNA-D.
 */
#pragma once
#include <stdint.h>

enum { CAL_READS_UNKNOWN = -1, CAL_READS_LOAD = 0, CAL_READS_OPEN = 1, CAL_READS_SHORT = 2 };  // as CAL_LOAD ...

// What raw S11 d[0..n) reads like. open: the raw OPEN measured earlier in
// this calibration, or NULL. f0: the frequency of d[0], in Hz.
//
// With the OPEN to compare against, a LOAD reflects far less than it, and a
// SHORT is the OPEN turned round (their ratio is -1 at every frequency,
// whatever the connector delay). Without it, a LOAD reflects little, and below
// 100 MHz the raw phase is near the ideal, so an OPEN reads near +1 and a
// SHORT near -1; higher up, delay turns it and only a LOAD can be told.
int cal_reads_as(const float (*d)[2], int n, const float (*open)[2], uint32_t f0);

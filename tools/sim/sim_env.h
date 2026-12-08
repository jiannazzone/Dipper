/*
 * The firmware state screens.c reads, for the PC simulator (tools/sim/sim.c).
 * On the H this comes from nanovna.h. make sim checks (tools/sim/check-env.sh)
 * that the values marked "// nanovna.h" still match it.
 *
 * GPL v3 or later, same as NanoVNA-D.
 */
#pragma once
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>

#define SWEEP_POINTS_MAX   101                  // nanovna.h
#define CALSTAT_APPLY      (1 << 5)             // nanovna.h
#define CALSTAT_INTERPOLATED (1 << 6)           // nanovna.h
#define REDRAW_CLRSCR      (1 << 4)             // nanovna.h
#define DIPPER_VERSION     "0.1.0-dev (sim)"

typedef uint32_t freq_t;

// Sweep data and settings, set by the simulator's scenarios
extern float    measured[1][SWEEP_POINTS_MAX][2];
extern uint16_t sim_sweep_points, sim_cal_status;
extern int      sim_vbat_mv;            // what adc_vbat_read() returns: mV, or -1 for none
#define sweep_points sim_sweep_points
#define cal_status   sim_cal_status
freq_t getFrequency(uint16_t idx);
int adc_vbat_read(void);

// Firmware helpers
#define plot_printf snprintf
#define vna_sqrtf   sqrtf
float vna_log10f_x_10(float x);
void request_to_redraw(uint16_t mask);

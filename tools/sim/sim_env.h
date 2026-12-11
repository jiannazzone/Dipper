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
#define CAL_LOAD           0                    // nanovna.h
#define CAL_OPEN           1                    // nanovna.h
#define CAL_SHORT          2                    // nanovna.h
#define CAL_TYPE_COUNT     3                    // nanovna.h
#define GEN_TEST_POINTS    101                  // nanovna.h
#define GEN_TEST_START     50000000U            // nanovna.h
#define GEN_TEST_STOP      900000000U           // nanovna.h
#define DIPPER_VERSION     "0.1.0-alpha.1"
#define DIPPER_BUILD       "sim"

typedef uint32_t freq_t;

// Sweep data and settings, set by the simulator's scenarios
extern float    measured[1][SWEEP_POINTS_MAX][2];
extern uint16_t sim_sweep_points, sim_cal_status;
extern freq_t   sim_cal_f0, sim_cal_f1;   // the calibration's range
extern float    sim_cal_data[3][SWEEP_POINTS_MAX][2];
extern int      sim_vbat_mv;            // what adc_vbat_read() returns: mV, or -1 for none
#define sweep_points sim_sweep_points
#define cal_status   sim_cal_status
#define cal_frequency0 sim_cal_f0
#define cal_frequency1 sim_cal_f1
#define cal_data     sim_cal_data
freq_t getFrequency(uint16_t idx);
int adc_vbat_read(void);
int caldata_find(freq_t start, freq_t stop, bool exact);
void select_range(freq_t start, freq_t stop);
void set_cw(freq_t f, uint16_t points);
int caldata_slot_for(freq_t start, freq_t stop);
int caldata_save(uint32_t id);
void cal_collect(uint16_t type);
void cal_done(void);
void generator_test(int8_t db[3][GEN_TEST_POINTS]);
int  caldata_stage(uint32_t id, freq_t start, freq_t stop, int type, const float (*raw)[2]);
int  caldata_staged(uint32_t id, freq_t start, freq_t stop, int type, float (*raw)[2]);
void caldata_erase(uint32_t id);
int  caldata_slot_free(uint32_t taken);
int  caldata_slot_oldest(uint32_t taken);
void cal_measure_raw(freq_t start, freq_t stop, uint16_t points, int type);
void cal_compute_save(freq_t start, freq_t stop, uint16_t points, uint32_t id);
#define CAL_STORE_POINTS   51                   // hardware.h

// Settings (config_t's fields the screens use)
typedef struct { uint16_t _vna_mode; uint8_t _band_mode, _ui_flags; } sim_config_t;
extern sim_config_t config;
#define VNA_MODE(idx)        (config._vna_mode & (1 << (idx)))
#define VNA_MODE_FLIP_DISPLAY 2
#define VNA_MODE_JOG_REVERSE 5
int  config_save(void);
void si5351_set_band_mode(uint16_t t);
bool ui_touch_cal_exec(void);

// Firmware helpers
#define plot_printf snprintf
#define vna_sqrtf   sqrtf
float vna_log10f_x_10(float x);
void request_to_redraw(uint16_t mask);

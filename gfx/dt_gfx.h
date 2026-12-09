/*
 * Drawing layer: a small display list rendered in horizontal strips (bands)
 * into one pixel buffer, then sent to the LCD. Everything in a band is
 * composed before it is sent, so anti-aliased text blends into the real
 * background and nothing flickers.
 *
 * From DipStick-H (github.com/jiannazzone/NanoVNA-DipStick-H, dba10e9), by way
 * of DipStick by HamRadioDude (Dude Tested). Dipper lays screens out at the
 * LCD's own 240 x 320, so DipStick's 320 x 480 layout scaling is gone.
 *
 * Pure C with no firmware dependencies, so it also runs on a PC to render
 * pixel-exact previews.
 *
 * GPL v3 or later, same as NanoVNA-D.
 */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "dt_fonts.h"

// The 2.8" NanoVNA-H's LCD in portrait. Screens are laid out in its pixels.
#define DT_LCD_W 240
#define DT_LCD_H 320
#define DT_W DT_LCD_W
#define DT_H DT_LCD_H

// Math. On the H (no FPU) libm's float functions would add about 2 KB; the
// firmware's own (vna_math.c) are linked already.
float vna_sqrtf(float x);
float vna_atan2f(float y, float x);
float vna_log10f_x_10(float x);
#define dt_sqrtf(x)     vna_sqrtf(x)
#define dt_atan2f(y, x) vna_atan2f(y, x)
#define dt_log10f(x)    (0.1f * vna_log10f_x_10(x))

typedef uint16_t dt_color_t;                 // standard RGB565
#define DT_RGB(r, g, b) ((dt_color_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))

enum { DT_LEFT = 0, DT_CENTER = 1, DT_RIGHT = 2 };

// Display list limits (Dipper's peaks in the simulator, 75 primitives and 312
// coordinates, with room to spare)
#define DT_MAX_PRIMS    96
#define DT_MAX_POINTS  420                      // int16 coordinates: 210 points
#define DT_TEXT_POOL  2048                      // most text is drawn by reference
#define DT_PRIM_BYTES   20                      // one primitive on the MCU (32-bit pointers)
// Memory for the display list (prims, points, then text): set before the first
// frame. It needs at least DT_GFX_MIN_MEMORY bytes plus room for dt_strdup() text.
#define DT_GFX_MIN_MEMORY (DT_MAX_PRIMS * DT_PRIM_BYTES + DT_MAX_POINTS * 2 + 64)
void dt_gfx_set_memory(void *mem, uint32_t size);

// Start a new frame (clears the display list)
void dt_gfx_begin(dt_color_t background);

// Primitives (coordinates in LCD pixels, DT_W x DT_H)
void dt_rect(int x, int y, int w, int h, dt_color_t c);
void dt_frame(int x, int y, int w, int h, int t, dt_color_t c);
void dt_hline(int x, int y, int w, int t, dt_color_t c);
void dt_vline(int x, int y, int h, int t, dt_color_t c);
void dt_hdash(int x, int y, int w, int t, int on, int off, dt_color_t c);
void dt_vdash(int x, int y, int h, int t, int on, int off, dt_color_t c);
void dt_polyline(const int16_t *xy, int n, int thick, dt_color_t c);  // open line, n points
// Room for n points (x, y pairs) in the display list, NULL if full: fill it, then
// pass it to dt_polyline (no copy, no buffer of the caller's own)
int16_t *dt_points(int n);
void dt_circle(int cx16, int cy16, int r16, int thick, dt_color_t c);  // outline; center and radius in 1/16 px
// Text: y is the top of the font's line box; x is the anchor for the alignment
// The string is referenced, not copied: it must stay valid until the frame is
// rendered (a literal, the model's, or one from dt_strdup)
void dt_text(int x, int y, const dt_font_t *f, dt_color_t c, int align, const char *s);
void dt_text_n(int x, int y, const dt_font_t *f, dt_color_t c, int align, const char *s, int n);   // first n chars
int  dt_text_width(const dt_font_t *f, const char *s);               // in pixels
int  dt_text_width_n(const dt_font_t *f, const char *s, int n);
// Copy a string into the frame's text pool (for strings built on the stack)
const char *dt_strdup(const char *s);

// Render LCD rows [y0, y1) through a pixel buffer of buf_pixels pixels.
// flush() receives each finished band: pixels are byte-swapped RGB565, ready for the LCD.
// It returns the buffer for the next band: buf again, or another of buf_pixels
// pixels (the next band is then drawn while this one is still being sent).
typedef uint16_t *(*dt_flush_t)(int y, int h, const uint16_t *buf);
void dt_gfx_render(int y0, int y1, uint16_t *buf, int buf_pixels, dt_flush_t flush);

// Frame statistics (for tests)
int dt_gfx_prim_count(void);
int dt_gfx_overflow(void);
// Display list in use by this frame: primitives, point coordinates (int16), text pool bytes
void dt_gfx_usage(int *prims, int *points, int *text);
#ifdef DT_GFX_PEAKS
void dt_gfx_peaks(int *prims, int *points, int *text);   // largest over every frame rendered (tests)
int  dt_gfx_overflow_frames(void);                        // frames that did not fit (tests)
// Text drawn over other text in this frame: the first pair's strings in out, 0 if none (tests)
int  dt_gfx_text_overlap(char *out, int len);
// A character drawn in a font that lacks it: which, in out, 0 if none (tests)
int  dt_gfx_missing_glyph(char *out, int len);
#endif

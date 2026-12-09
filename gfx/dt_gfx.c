/*
 * Drawing layer, see dt_gfx.h
 * GPL v3 or later, same as NanoVNA-D.
 */
#include <string.h>
#include <math.h>
#ifdef DT_GFX_PEAKS
#include <stdio.h>
#endif
#include "dt_gfx.h"

enum { P_RECT, P_TEXT, P_LINE, P_HDASH, P_VDASH, P_CIRCLE };

// 20 bytes on the MCU: one pointer, the box, the color and four small fields
typedef struct {
  union {
    const char    *s;                    // text: s[0..b), font f
    struct { uint16_t first, n; } p;     // line: points[first..first+2n)
    struct { int16_t cx, cy; } o;        // circle center, 1/16 px; radius w (1/16 px), thickness a
  } u;
  int16_t  x, y, w, h;                   // bounding box (rect / dash) or text origin
  dt_color_t c;
  uint8_t  type;
  uint8_t  a, b, f;                      // dash on / off, line thickness, text length and font
} dt_prim_t;
#if UINTPTR_MAX == 0xFFFFFFFF
_Static_assert(sizeof(dt_prim_t) == DT_PRIM_BYTES, "DT_PRIM_BYTES must match dt_prim_t");
#endif

// Fonts by index (dt_font_table, generated with the fonts), so a text
// primitive holds one byte instead of a pointer
#define fonts dt_font_table
static uint8_t font_index(const dt_font_t *f) {
  for (uint8_t i = 0; i < DT_FONT_COUNT; i++) if (fonts[i] == f) return i;
  return DT_FONT_DEFAULT;
}

// Display list storage lives in caller-provided memory (part of spi_buffer, so
// it costs no RAM of its own)
static dt_prim_t *prims;
static int16_t   *points;
static char      *text_pool;
static int        max_prims, max_points, max_text;
static int        n_prims, n_points, n_text, overflow;

void dt_gfx_set_memory(void *mem, uint32_t size) {
  uint8_t *m = (uint8_t *)mem;
  uint32_t pr = DT_MAX_PRIMS * sizeof(dt_prim_t), pt = DT_MAX_POINTS * sizeof(int16_t);
  if (size < pr + pt + 64) { prims = NULL; return; }
  prims  = (dt_prim_t *)m;                  max_prims = DT_MAX_PRIMS;
  points = (int16_t *)(m + pr);             max_points = DT_MAX_POINTS;
  text_pool = (char *)(m + pr + pt);
  max_text = size - pr - pt;
  if (max_text > DT_TEXT_POOL) max_text = DT_TEXT_POOL;
}
static dt_color_t bg_color;

static dt_prim_t *add(uint8_t type, dt_color_t c) {
  if (!prims || n_prims >= max_prims) { overflow = 1; return NULL; }
  dt_prim_t *p = &prims[n_prims++];
  p->type = type;
  p->c = c;
  return p;
}

void dt_gfx_begin(dt_color_t background) {
  n_prims = n_points = n_text = overflow = 0;
  bg_color = background;
}

int dt_gfx_prim_count(void) { return n_prims; }
void dt_gfx_usage(int *np, int *npt, int *ntx) { *np = n_prims; *npt = n_points; *ntx = n_text; }
#ifdef DT_GFX_PEAKS
static int peak_prims, peak_points, peak_text, overflow_frames;
void dt_gfx_peaks(int *np, int *npt, int *ntx) { *np = peak_prims; *npt = peak_points; *ntx = peak_text; }
int dt_gfx_overflow_frames(void) { return overflow_frames; }
#endif
int dt_gfx_overflow(void)   { return overflow; }

const char *dt_strdup(const char *s) {
  int len = strlen(s) + 1;
  if (!prims || n_text + len > max_text) { overflow = 1; return ""; }
  char *d = &text_pool[n_text];
  memcpy(d, s, len);
  n_text += len;
  return d;
}

void dt_rect(int x, int y, int w, int h, dt_color_t c) {
  if (w <= 0 || h <= 0) return;
  dt_prim_t *p = add(P_RECT, c);
  if (!p) return;
  p->x = x; p->y = y; p->w = w; p->h = h;
}

void dt_frame(int x, int y, int w, int h, int t, dt_color_t c) {
  dt_rect(x, y, w, t, c);
  dt_rect(x, y + h - t, w, t, c);
  dt_rect(x, y + t, t, h - 2 * t, c);
  dt_rect(x + w - t, y + t, t, h - 2 * t, c);
}

void dt_hline(int x, int y, int w, int t, dt_color_t c) { dt_rect(x, y, w, t, c); }
void dt_vline(int x, int y, int h, int t, dt_color_t c) { dt_rect(x, y, t, h, c); }

void dt_hdash(int x, int y, int w, int t, int on, int off, dt_color_t c) {
  if (w <= 0 || t <= 0) return;
  if (on < 1) on = 1;
  if (off < 1) off = 1;
  dt_prim_t *p = add(P_HDASH, c);
  if (!p) return;
  p->x = x; p->y = y; p->w = w; p->h = t; p->a = on; p->b = off;
}

void dt_vdash(int x, int y, int h, int t, int on, int off, dt_color_t c) {
  if (h <= 0 || t <= 0) return;
  if (on < 1) on = 1;
  if (off < 1) off = 1;
  dt_prim_t *p = add(P_VDASH, c);
  if (!p) return;
  p->x = x; p->y = y; p->w = t; p->h = h; p->a = on; p->b = off;
}

static dt_prim_t *add_points(uint8_t type, const int16_t *xy, int n, dt_color_t c) {
  if (n < 2 || n_points + 2 * n > max_points) { overflow = 1; return NULL; }
  dt_prim_t *p = add(type, c);
  if (!p) return NULL;
  int minx = 32767, miny = 32767, maxx = -32768, maxy = -32768;
  int16_t *dst = &points[n_points];
  for (int i = 0; i < n; i++) {
    int x = xy[2 * i], y = xy[2 * i + 1];
    dst[2 * i] = x; dst[2 * i + 1] = y;
    if (x < minx) minx = x;
    if (x > maxx) maxx = x;
    if (y < miny) miny = y;
    if (y > maxy) maxy = y;
  }
  p->u.p.first = n_points; p->u.p.n = n;
  n_points += 2 * n;
  p->x = minx; p->y = miny; p->w = maxx - minx + 1; p->h = maxy - miny + 1;
  return p;
}

// Room for n points in the display list itself, to fill in place before
// dt_polyline with the same pointer (it then copies nothing)
int16_t *dt_points(int n) {
  if (!prims || n < 2 || n_points + 2 * n > max_points) { overflow = 1; return NULL; }
  return &points[n_points];
}

void dt_polyline(const int16_t *xy, int n, int thick, dt_color_t c) {
  if (thick < 1) thick = 1;
  dt_prim_t *p = add_points(P_LINE, xy, n, c);
  if (!p) return;
  p->a = thick;
  p->x -= thick; p->y -= thick; p->w += 2 * thick; p->h += 2 * thick;
}

void dt_circle(int cx16, int cy16, int r16, int thick, dt_color_t c) {
  if (r16 <= 0 || thick <= 0) return;
  dt_prim_t *p = add(P_CIRCLE, c);
  if (!p) return;
  int ext = r16 + thick * 8 + 15;                      // outer edge, rounded up (1/16 px)
  p->x = (cx16 - ext) >> 4; p->y = (cy16 - ext) >> 4;  // the box's rows: y, h
  p->h = (2 * ext >> 4) + 2;
  p->w = r16;                                          // w holds the radius, not the box width
  p->a = thick;
  p->u.o.cx = cx16; p->u.o.cy = cy16;
}

// The font's glyph for ch, NULL if it has none
static const dt_glyph_t *glyph_of(const dt_font_t *f, uint8_t ch) {
  if (ch < f->first || ch > f->last) return NULL;
  const dt_glyph_t *g;
  if (f->map) {
    uint8_t k = f->map[ch - f->first];
    if (k == 0xFF) return NULL;
    g = &f->g[k];
  } else
    g = &f->g[ch - f->first];
  return g->adv || g->w ? g : NULL;                    // an empty entry: not in the font
}

// What to draw for ch: its glyph, else '?', else nothing (NULL)
static const dt_glyph_t *glyph(const dt_font_t *f, uint8_t ch) {
  const dt_glyph_t *g = glyph_of(f, ch);
  return g ? g : glyph_of(f, '?');
}

static int lcd_text_width(const dt_font_t *f, const char *s, int n) {
  int w = 0;
  for (; n > 0 && *s; s++, n--) {
    const dt_glyph_t *g = glyph(f, (uint8_t)*s);
    if (g) w += g->adv;
  }
  return w;
}
int dt_text_width_n(const dt_font_t *f, const char *s, int n) { return lcd_text_width(f, s, n); }
int dt_text_width(const dt_font_t *f, const char *s) { return dt_text_width_n(f, s, 0x7fff); }

void dt_text_n(int x, int y, const dt_font_t *f, dt_color_t c, int align, const char *s, int n) {
  if (!s || !*s || n <= 0) return;
  if (n > 255) n = 255;
  int w = lcd_text_width(f, s, n);
  if (align == DT_CENTER) x -= w / 2;
  else if (align == DT_RIGHT) x -= w;
  dt_prim_t *p = add(P_TEXT, c);
  if (!p) return;
  p->x = x; p->y = y; p->w = w; p->h = f->height;
  p->u.s = s; p->b = n; p->f = font_index(f);
}

void dt_text(int x, int y, const dt_font_t *f, dt_color_t c, int align, const char *s) {
  if (s) dt_text_n(x, y, f, c, align, s, strlen(s));
}

//------------------------------------------------------------------------------
// Rendering
//------------------------------------------------------------------------------
static uint16_t *band;          // current band buffer
static int band_y, band_h;

#define SWAP16(v) ((uint16_t)(((v) >> 8) | ((v) << 8)))

static void fill(int x, int y, int w, int h, dt_color_t c) {
  int x1 = x + w, y1 = y + h;
  if (x < 0) x = 0;
  if (x1 > DT_LCD_W) x1 = DT_LCD_W;
  if (y < band_y) y = band_y;
  if (y1 > band_y + band_h) y1 = band_y + band_h;
  uint16_t v = SWAP16(c);
  for (; y < y1; y++) {
    uint16_t *row = &band[(y - band_y) * DT_LCD_W];
    for (int i = x; i < x1; i++) row[i] = v;
  }
}

// Blend color c over the band pixel with alpha a (0..15)
static inline void blend(int x, int y, dt_color_t c, int a) {
  if (a <= 0 || (unsigned)x >= DT_LCD_W) return;
  y -= band_y;
  if ((unsigned)y >= (unsigned)band_h) return;
  uint16_t *d = &band[y * DT_LCD_W + x];
  if (a >= 15) { *d = SWAP16(c); return; }
  uint16_t b = SWAP16(*d);
  unsigned na = 15 - a;
  unsigned br = b >> 11, bg = (b >> 5) & 63, bb = b & 31;
  unsigned fr = c >> 11, fg = (c >> 5) & 63, fb = c & 31;
  // v / 15 as (v * 2185) >> 15: exact for v < 4694 (here v <= 63 * 15 + 7), and
  // no software divide on the M0
  unsigned r = ((fr * a + br * na + 7) * 2185) >> 15;
  unsigned g = ((fg * a + bg * na + 7) * 2185) >> 15;
  unsigned bl = ((fb * a + bb * na + 7) * 2185) >> 15;
  *d = SWAP16((uint16_t)((r << 11) | (g << 5) | bl));
}

static void draw_glyph(int gx, int gy, const dt_font_t *f, const dt_glyph_t *g, dt_color_t c) {
  int w = g->w, h = g->h;
  if (w == 0 || h == 0) return;
  int r0 = band_y - gy, r1 = band_y + band_h - gy;    // rows inside this band
  if (r0 < 0) r0 = 0;
  if (r1 > h) r1 = h;
  if (r0 >= r1) return;
  const uint8_t *d = f->bits + g->off;
  if (!f->rle) {
    for (int r = r0; r < r1; r++)
      for (int col = 0; col < w; col++) {
        int i = r * w + col;
        int a = (i & 1) ? (d[i >> 1] & 15) : (d[i >> 1] >> 4);
        if (a) blend(gx + col, gy + r, c, a);
      }
    return;
  }
  // Run-length: byte = value << 4 | (run - 1); decode from the start, skip rows above the band.
  // row, col: where pos is in the glyph (kept as it goes, no divides)
  int pos = 0, end = r1 * w, start = r0 * w, row = 0, col = 0;
  while (pos < end) {
    uint8_t v = *d++;
    int a = v >> 4, n = (v & 15) + 1;
    if (a && pos + n > start) {
      for (int i = pos; i < pos + n && i < end; i++) {
        if (i >= start) blend(gx + col, gy + row, c, a);
        if (++col == w) { col = 0; row++; }
      }
    } else {
      for (col += n; col >= w; col -= w) row++;
    }
    pos += n;
  }
}

static void draw_text(const dt_prim_t *p) {
  int x = p->x;
  const dt_font_t *f = fonts[p->f];
  const char *s = p->u.s;
  for (int n = p->b; n > 0 && *s; s++, n--) {
    const dt_glyph_t *g = glyph(f, (uint8_t)*s);
    if (!g) continue;
    draw_glyph(x + g->xo, p->y + g->yo, f, g, p->c);
    x += g->adv;
  }
}

// Thick line: step along the major axis, square brush. A step's y only moves
// one way along a segment, so each band draws only the steps that reach it:
// the first found by bisection (a long steep segment would otherwise walk
// all its steps, with two divides each, in every band it crosses)
static void draw_line(const dt_prim_t *p) {
  const int16_t *xy = &points[p->u.p.first];
  int t = p->a, h0 = t / 2;
  int ylo = band_y + h0 - t + 1, yhi = band_y + band_h - 1 + h0;   // brush rows [y - h0, y - h0 + t) meet the band
  for (int i = 0; i + 1 < p->u.p.n; i++) {
    int x0 = xy[2 * i], y0 = xy[2 * i + 1], x1 = xy[2 * i + 2], y1 = xy[2 * i + 3];
    if ((y0 > y1 ? y0 : y1) < ylo || (y0 < y1 ? y0 : y1) > yhi) continue;
    int dx = x1 - x0, dy = y1 - y0;
    int adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
    int steps = adx > ady ? adx : ady;
    if (steps == 0) steps = 1;
    int rx = dx >= 0 ? steps / 2 : -steps / 2, ry = dy >= 0 ? steps / 2 : -steps / 2;
    int lo = 0, hi = steps + 1;                       // the first step whose y reaches the band
    while (lo < hi) {
      int mid = (lo + hi) >> 1, y = y0 + (dy * mid + ry) / steps;
      if (dy >= 0 ? y >= ylo : y <= yhi) hi = mid; else lo = mid + 1;
    }
    for (int s = lo; s <= steps; s++) {
      int y = y0 + (dy * s + ry) / steps;
      if (dy >= 0 ? y > yhi : y < ylo) break;          // past the band
      int x = x0 + (dx * s + rx) / steps;
      fill(x - h0, y - h0, t, t, p->c);
    }
  }
}

static void draw_dash(const dt_prim_t *p) {
  int on = p->a, period = p->a + p->b;
  if (p->type == P_HDASH) {
    for (int x = 0; x < p->w; x += period)
      fill(p->x + x, p->y, on < p->w - x ? on : p->w - x, p->h, p->c);
  } else {
    int ya = p->y > band_y ? p->y : band_y;
    int yb = p->y + p->h < band_y + band_h ? p->y + p->h : band_y + band_h;
    if (ya >= yb) return;
    for (int y = ya, k = (ya - p->y) % period; y < yb; y++) {   // k: where y is in the period
      if (k < on) fill(p->x, y, p->w, 1, p->c);
      if (++k == period) k = 0;
    }
  }
}

// Circle outline: a ring of the given thickness, as one or two spans per row
static int round_px(float x) {                       // floorf(x + 0.5f), without libm
  x += 0.5f;
  int i = (int)x;
  return x < i ? i - 1 : i;
}

static void span(float xa, float xb, int y, dt_color_t c) {
  int a = round_px(xa), b = round_px(xb);
  if (b <= a) b = a + 1;                               // never a gap in the ring
  fill(a, y, b - a, 1, c);
}

static void draw_circle(const dt_prim_t *p) {
  float cx = p->u.o.cx / 16.0f, cy = p->u.o.cy / 16.0f, r = p->w / 16.0f;
  float ro = r + p->a * 0.5f, ri = r - p->a * 0.5f;
  int ya = p->y > band_y ? p->y : band_y;
  int yb = p->y + p->h < band_y + band_h ? p->y + p->h : band_y + band_h;
  for (int y = ya; y < yb; y++) {
    float dy = y + 0.5f - cy, d2 = dy * dy;
    if (d2 >= ro * ro) continue;
    float xo = dt_sqrtf(ro * ro - d2);
    if (ri > 0 && d2 < ri * ri) {
      float xi = dt_sqrtf(ri * ri - d2);
      span(cx - xo, cx - xi, y, p->c);
      span(cx + xi, cx + xo, y, p->c);
    } else
      span(cx - xo, cx + xo, y, p->c);
  }
}

void dt_gfx_render(int y0, int y1, uint16_t *buf, int buf_pixels, dt_flush_t flush) {
  int bh = buf_pixels / DT_LCD_W;
  if (bh < 1 || !prims) return;
  if (y0 < 0) y0 = 0;
  if (y1 > DT_LCD_H) y1 = DT_LCD_H;
  band = buf;
#ifdef DT_GFX_PEAKS
  if (n_prims > peak_prims) peak_prims = n_prims;
  if (n_points > peak_points) peak_points = n_points;
  if (n_text > peak_text) peak_text = n_text;
  if (overflow) overflow_frames++;
#endif
  for (band_y = y0; band_y < y1; band_y += bh) {
    band_h = (band_y + bh <= y1) ? bh : y1 - band_y;
    fill(0, band_y, DT_LCD_W, band_h, bg_color);
    for (int i = 0; i < n_prims; i++) {
      const dt_prim_t *p = &prims[i];
      if (p->y >= band_y + band_h || p->y + p->h <= band_y) continue;   // not in this band
      switch (p->type) {
        case P_RECT:  fill(p->x, p->y, p->w, p->h, p->c); break;
        case P_TEXT:  draw_text(p); break;
        case P_LINE:  draw_line(p); break;
        case P_HDASH:
        case P_VDASH: draw_dash(p); break;
        case P_CIRCLE: draw_circle(p); break;
      }
    }
    band = flush(band_y, band_h, band);
  }
}

#ifdef DT_GFX_PEAKS
// The ink of a text primitive: the box its glyphs cover, in LCD pixels
static void text_ink(const dt_prim_t *p, int *x0, int *y0, int *x1, int *y1) {
  const dt_font_t *f = fonts[p->f];
  int x = p->x;
  *x0 = *y0 = 1 << 14; *x1 = *y1 = -(1 << 14);
  for (int n = 0; n < p->b && p->u.s[n]; n++) {
    const dt_glyph_t *g = glyph(f, (uint8_t)p->u.s[n]);
    if (!g) continue;
    if (g->w && g->h) {
      if (x + g->xo < *x0) *x0 = x + g->xo;
      if (x + g->xo + g->w > *x1) *x1 = x + g->xo + g->w;
      if (p->y + g->yo < *y0) *y0 = p->y + g->yo;
      if (p->y + g->yo + g->h > *y1) *y1 = p->y + g->yo + g->h;
    }
    x += g->adv;
  }
}

int dt_gfx_missing_glyph(char *out, int len) {
  for (int i = 0; i < n_prims; i++) {
    const dt_prim_t *p = &prims[i];
    if (p->type != P_TEXT) continue;
    for (int n = 0; n < p->b && p->u.s[n]; n++) {
      uint8_t ch = (uint8_t)p->u.s[n];
      if (!glyph_of(fonts[p->f], ch)) {
        snprintf(out, len, "0x%02x in \"%.*s\" (font %d)", ch, p->b, p->u.s, p->f);
        return 1;
      }
    }
  }
  return 0;
}

int dt_gfx_text_overlap(char *out, int len) {
  for (int i = 0; i < n_prims; i++) {
    if (prims[i].type != P_TEXT) continue;
    int a0, b0, a1, b1;
    text_ink(&prims[i], &a0, &b0, &a1, &b1);
    for (int j = i + 1; j < n_prims; j++) {
      if (prims[j].type != P_TEXT) continue;
      int c0, d0, c1, d1;
      text_ink(&prims[j], &c0, &d0, &c1, &d1);
      bool hidden = false;                       // under a box drawn between them (it is covered)
      for (int k = i + 1; k < j && !hidden; k++)
        hidden = prims[k].type == P_RECT && prims[k].x <= a0 && prims[k].y <= b0 &&
                 prims[k].x + prims[k].w >= a1 && prims[k].y + prims[k].h >= b1;
      if (!hidden && a0 < c1 && c0 < a1 && b0 < d1 && d0 < b1) {
        snprintf(out, len, "\"%.*s\" overlaps \"%.*s\"", prims[i].b, prims[i].u.s, prims[j].b, prims[j].u.s);
        return 1;
      }
    }
  }
  return 0;
}
#endif

/*
 * Calibration slots in flash, compact enough for one per band. Included by
 * data_storage.c (and by the host test, tools/sim/cal_store_test.c); not
 * built on its own.
 *
 * A full calibration in RAM is 101 points x 3 error terms x 2 floats, 2.4 KB:
 * too big for a slot per band in the H's 128 KB of flash. A slot keeps:
 *  - the settings: properties_t up to _reserved (sweep and calibration range,
 *    calibration state, electrical delay);
 *  - the error terms at CAL_STORE_POINTS points across the calibration range
 *    (every other point of a 101-point calibration, so nothing is resampled),
 *    as IEEE half floats (11 significant bits; Ed, Es and Er need far less
 *    for SWR);
 *  - a save counter (the highest is the last slot saved) and a checksum.
 * That is 660 bytes, three to a 2 KB flash page. On recall the calibration
 * has CAL_STORE_POINTS points, and the sweep interpolates the error terms
 * between them as it does for any calibration made over another range.
 *
 * Saving rewrites the slot's page, built in spi_buffer, so it must not run
 * while the screen is drawing: call it from the sweep / UI thread, between
 * frames.
 *
 * GPL v3 or later, same as NanoVNA-D.
 */
#include <stddef.h>

#define CAL_HDR_SIZE  offsetof(properties_t, _reserved)

typedef struct {
  uint8_t  hdr[CAL_HDR_SIZE];                         // properties_t up to _reserved (magic first)
  uint32_t seq;                                       // save counter: the highest is the last saved
  uint16_t cal[CAL_TYPE_COUNT][CAL_STORE_POINTS][2];  // error terms, IEEE half floats
  uint32_t checksum;
} cal_rec_t;

#define CAL_RECS_PER_PAGE   (FLASH_PAGESIZE / sizeof(cal_rec_t))

_Static_assert(CAL_HDR_SIZE % 4 == 0, "records stay aligned for get_properties()");
_Static_assert(sizeof(cal_rec_t) % 4 == 0, "records stay aligned in a page");
_Static_assert(FLASH_PAGESIZE / sizeof(cal_rec_t) == CAL_SLOTS_PER_PAGE, "CAL_SLOTS_PER_PAGE matches the record size");
_Static_assert(FLASH_PAGESIZE <= SPI_BUFFER_SIZE * sizeof(pixel_t), "a page is built in spi_buffer");
_Static_assert(CAL_STORE_POINTS <= SWEEP_POINTS_MAX && CAL_STORE_POINTS >= 2, "stored points");
_Static_assert(SAVEAREA_MAX <= 31, "31 means none in the backup registers");

//------------------------------------------------------------------------------
// IEEE 754 half precision, rounded to nearest even
//------------------------------------------------------------------------------
static uint16_t float_to_half(float f) {
  union { float f; uint32_t u; } v = {f};
  uint32_t sign = (v.u >> 16) & 0x8000, fe = (v.u >> 23) & 0xFF, m = v.u & 0x7FFFFF;
  if (fe == 0xFF) return sign | 0x7C00 | (m ? 0x200 : 0);       // inf, NaN
  int32_t e = (int32_t)fe - 127 + 15;
  if (e >= 31) return sign | 0x7BFF;                            // too big: the largest half
  if (e <= 0) {                                                 // subnormal or zero
    if (e < -10) return sign;
    m |= 0x800000;
    uint32_t shift = 14 - e, h = m >> shift;
    uint32_t rem = m & ((1u << shift) - 1), halfway = 1u << (shift - 1);
    if (rem > halfway || (rem == halfway && (h & 1))) h++;
    return sign | h;
  }
  uint32_t h = ((uint32_t)e << 10) | (m >> 13), rem = m & 0x1FFF;
  if (rem > 0x1000 || (rem == 0x1000 && (h & 1))) h++;         // a carry into the exponent is right
  if (h > 0x7BFF) h = 0x7BFF;
  return sign | h;
}

static float half_to_float(uint16_t h) {
  union { float f; uint32_t u; } v;
  uint32_t sign = (uint32_t)(h & 0x8000) << 16, m = h & 0x3FF;
  int32_t e = (h >> 10) & 0x1F;
  if (e == 31) v.u = sign | 0x7F800000 | (m << 13);             // inf, NaN
  else if (e) v.u = sign | ((uint32_t)(e - 15 + 127) << 23) | (m << 13);
  else if (!m) v.u = sign;                                      // zero
  else {                                                        // subnormal: normalize
    e = 1;
    while (!(m & 0x400)) { m <<= 1; e--; }
    v.u = sign | ((uint32_t)(e - 15 + 127) << 23) | ((m & 0x3FF) << 13);
  }
  return v.f;
}

//------------------------------------------------------------------------------
// Records
//------------------------------------------------------------------------------
static const cal_rec_t *cal_rec(uint32_t id) {
  uintptr_t page = CAL_AREA_ADDR + (id / CAL_RECS_PER_PAGE) * FLASH_PAGESIZE;
  return (const cal_rec_t *)(page + (id % CAL_RECS_PER_PAGE) * sizeof(cal_rec_t));
}

static bool cal_rec_ok(const cal_rec_t *r) {
  return ((const properties_t *)r->hdr)->magic == PROPERTIES_MAGIC &&
         checksum(r, sizeof *r - sizeof r->checksum) == r->checksum;
}

static const cal_rec_t *cal_valid(uint32_t id) {
  if (id >= SAVEAREA_MAX) return NULL;
  const cal_rec_t *r = cal_rec(id);
  return cal_rec_ok(r) ? r : NULL;
}

// The error term at stored point k, from a calibration of `points` points
static float cal_resample(float (*d)[2], int points, int k, int part) {
  uint32_t num = (uint32_t)k * (points - 1), i = num / (CAL_STORE_POINTS - 1);
  float t = (float)(num % (CAL_STORE_POINTS - 1)) / (CAL_STORE_POINTS - 1);
  if (i >= (uint32_t)points - 1) return d[points - 1][part];
  return d[i][part] + t * (d[i + 1][part] - d[i][part]);
}

//------------------------------------------------------------------------------
// Slot API
//------------------------------------------------------------------------------
// Changing slot id: its page is copied to spi_buffer, the record changed
// there (the pointer returned), then the page written back by cal_page_end()
static cal_rec_t *cal_page_begin(uint32_t id) {
  lcd_bulk_finish();
  uint8_t *page = (uint8_t *)spi_buffer;
  memcpy(page, (const uint8_t *)cal_rec(id - id % CAL_RECS_PER_PAGE), FLASH_PAGESIZE);
  return (cal_rec_t *)(page + (id % CAL_RECS_PER_PAGE) * sizeof(cal_rec_t));
}
static void cal_page_end(uint32_t id) {
  flash_program_half_word_buffer((uint16_t *)(uintptr_t)cal_rec(id - id % CAL_RECS_PER_PAGE),
                                 (uint16_t *)spi_buffer, FLASH_PAGESIZE);
}

int caldata_save(uint32_t id) {
  if (id >= SAVEAREA_MAX)
    return -1;
  uint32_t seq = 0;
  for (uint32_t i = 0; i < SAVEAREA_MAX; i++) {
    const cal_rec_t *r = cal_valid(i);
    if (r && r->seq >= seq) seq = r->seq + 1;
  }
  cal_rec_t *r = cal_page_begin(id);

  current_props.magic = PROPERTIES_MAGIC;
  memcpy(r->hdr, &current_props, CAL_HDR_SIZE);
  properties_t *h = (properties_t *)r->hdr;                     // settings only (before _reserved)
  int points = current_props._cal_sweep_points;
  if (points < 2 || points > SWEEP_POINTS_MAX) points = 2;
  h->_cal_sweep_points = CAL_STORE_POINTS;
  r->seq = seq;
  for (int t = 0; t < CAL_TYPE_COUNT; t++)
    for (int k = 0; k < CAL_STORE_POINTS; k++)
      for (int p = 0; p < 2; p++)
        r->cal[t][k][p] = float_to_half(cal_resample(current_props._cal_data[t], points, k, p));
  r->checksum = checksum(r, sizeof *r - sizeof r->checksum);
  cal_page_end(id);

  lastsaveid = id;
  return 0;
}

// Only the fields before _reserved are valid (see nanovna.h)
const properties_t *get_properties(uint32_t id) {
  const cal_rec_t *r = cal_valid(id);
  return r ? (const properties_t *)r->hdr : NULL;
}

int caldata_recall(uint32_t id) {
  lastsaveid = NO_SAVE_SLOT;
  if (id == NO_SAVE_SLOT)
    return 0;
  const cal_rec_t *r = cal_valid(id);
  if (r == NULL)
    return 1;
  memcpy(&current_props, r->hdr, CAL_HDR_SIZE);
  memset(current_props._reserved, 0, sizeof current_props._reserved);
  for (int t = 0; t < CAL_TYPE_COUNT; t++)
    for (int k = 0; k < CAL_STORE_POINTS; k++)
      for (int p = 0; p < 2; p++)
        current_props._cal_data[t][k][p] = half_to_float(r->cal[t][k][p]);
  lastsaveid = id;
  return 0;
}

// The slot saved last, -1 none
int caldata_last_saved(void) {
  int last = -1;
  uint32_t seq = 0;
  for (uint32_t i = 0; i < SAVEAREA_MAX; i++) {
    const cal_rec_t *r = cal_valid(i);
    if (r && (last < 0 || r->seq > seq)) { last = i; seq = r->seq; }
  }
  return last;
}

// The slot calibrated over start..stop (exact), or else (not exact) the one
// with the narrowest calibration range that covers start..stop. -1 none.
int caldata_find(freq_t start, freq_t stop, bool exact) {
  int best = -1;
  freq_t best_span = 0;
  for (uint32_t i = 0; i < SAVEAREA_MAX; i++) {
    const cal_rec_t *r = cal_valid(i);
    if (!r) continue;
    const properties_t *p = (const properties_t *)r->hdr;
    freq_t a = p->_cal_frequency0, z = p->_cal_frequency1;
    if (!(p->_cal_status & CALSTAT_APPLY)) continue;
    if (exact ? (a != start || z != stop) : (a > start || z < stop)) continue;
    if (best < 0 || z - a < best_span) { best = i; best_span = z - a; }
  }
  return best;
}

// The slot to save a calibration over start..stop in: the one already
// calibrated over that range, else an empty one, else the one saved longest ago
int caldata_slot_for(freq_t start, freq_t stop) {
  int empty = -1, oldest = -1;
  uint32_t oldest_seq = 0;
  for (uint32_t i = 0; i < SAVEAREA_MAX; i++) {
    const cal_rec_t *r = cal_valid(i);
    if (!r) { if (empty < 0) empty = i; continue; }
    const properties_t *p = (const properties_t *)r->hdr;
    if (p->_cal_frequency0 == start && p->_cal_frequency1 == stop) return i;
    if (oldest < 0 || r->seq < oldest_seq) { oldest = i; oldest_seq = r->seq; }
  }
  return empty >= 0 ? empty : oldest;
}

//------------------------------------------------------------------------------
// Staging, for calibrating many bands in one pass (#43): a band's raw OPEN,
// SHORT and LOAD readings (at CAL_STORE_POINTS points, as half floats) wait
// in a slot marked CAL_STAGE_MAGIC, which never counts as a calibration,
// until all three are in and the band's error terms replace them.
//------------------------------------------------------------------------------
#define CAL_STAGE_MAGIC 0x44495053      // "DIPS"

static bool cal_staged(const cal_rec_t *r, freq_t start, freq_t stop) {
  const properties_t *h = (const properties_t *)r->hdr;
  return h->magic == CAL_STAGE_MAGIC && checksum(r, sizeof *r - sizeof r->checksum) == r->checksum &&
         h->_cal_frequency0 == start && h->_cal_frequency1 == stop;
}

// Keep raw reading type (CAL_LOAD ...) of start..stop in slot id; the other
// two already staged there for the same range stay
int caldata_stage(uint32_t id, freq_t start, freq_t stop, int type, const float (*raw)[2]) {
  if (id >= SAVEAREA_MAX || type < 0 || type >= CAL_TYPE_COUNT)
    return -1;
  bool same = cal_staged(cal_rec(id), start, stop);
  cal_rec_t *r = cal_page_begin(id);
  if (!same) {
    memset(r, 0, sizeof *r);
    properties_t *h = (properties_t *)r->hdr;
    h->magic = CAL_STAGE_MAGIC;
    h->_frequency0 = h->_cal_frequency0 = start;
    h->_frequency1 = h->_cal_frequency1 = stop;
    h->_cal_sweep_points = CAL_STORE_POINTS;
  }
  for (int k = 0; k < CAL_STORE_POINTS; k++)
    for (int p = 0; p < 2; p++)
      r->cal[type][k][p] = float_to_half(raw[k][p]);
  r->checksum = checksum(r, sizeof *r - sizeof r->checksum);
  cal_page_end(id);
  return 0;
}

// Raw reading type of start..stop staged in slot id, into raw; -1 none
int caldata_staged(uint32_t id, freq_t start, freq_t stop, int type, float (*raw)[2]) {
  if (id >= SAVEAREA_MAX || type < 0 || type >= CAL_TYPE_COUNT || !cal_staged(cal_rec(id), start, stop))
    return -1;
  const cal_rec_t *r = cal_rec(id);
  for (int k = 0; k < CAL_STORE_POINTS; k++)
    for (int p = 0; p < 2; p++)
      raw[k][p] = half_to_float(r->cal[type][k][p]);
  return 0;
}

// Empty slot id: no calibration, nothing staged
void caldata_erase(uint32_t id) {
  if (id >= SAVEAREA_MAX)
    return;
  cal_rec_t *r = cal_page_begin(id);
  memset(r, 0, sizeof *r);
  cal_page_end(id);
}

// A slot with no calibration in it (empty, or only staged), not in taken
// (a bit per slot); -1 none
int caldata_slot_free(uint32_t taken) {
  for (uint32_t i = 0; i < SAVEAREA_MAX; i++)
    if (!(taken & (1u << i)) && !cal_valid(i)) return i;
  return -1;
}

// The calibration saved longest ago, not in taken; -1 none
int caldata_slot_oldest(uint32_t taken) {
  int best = -1;
  uint32_t seq = 0;
  for (uint32_t i = 0; i < SAVEAREA_MAX; i++) {
    const cal_rec_t *r = cal_valid(i);
    if (!r || (taken & (1u << i))) continue;
    if (best < 0 || r->seq < seq) { best = i; seq = r->seq; }
  }
  return best;
}

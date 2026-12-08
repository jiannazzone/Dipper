/*
 * Calibration slots kept on the SD card. Included by data_storage.c (and by
 * the host test, tools/sim/cal_sd_test.c); not built on its own.
 *
 * From DipStick-H's vna_modules/dt_cal_sd.c (github.com/jiannazzone/NanoVNA-DipStick-H),
 * adapted for Dipper: more slots (one per band in the band picker, plus spare),
 * so the masks are 32 bits and the index keeps each slot's settings up to
 * _reserved, not the whole header.
 *
 * Flash is too small for a calibration per band, so:
 *  - each slot is the card file DIPPER/SLOTnn.CAL: a whole properties_t;
 *  - flash keeps an index (one page) with every slot's settings (the part of
 *    properties_t before _reserved) and checksum, so finding the calibration
 *    for a band needs no card access;
 *  - flash also keeps a copy of the last slot saved, so it loads with no card
 *    and without waiting for one.
 *
 * Saving writes the card, then the flash copy, then the index. The index is
 * written last and is what makes a save count. Loading checks the data
 * against the checksum the index has for that slot, so a stale or foreign
 * file on the card is refused rather than used.
 *
 * The card's file buffers live at the end of spi_buffer, and the new index is
 * built at its start, so none of this may run while the screen is drawing:
 * call it from the sweep / UI thread, between frames.
 *
 * GPL v3 or later, same as NanoVNA-D.
 */
#include <stddef.h>

#define CAL_HDR_SIZE        offsetof(properties_t, _reserved)
#define CAL_INDEX_MAGIC     0x44504331      // "DPC1"
#define CAL_NO_COPY         0xFF
#define CAL_SD_DIR          "DIPPER"

typedef struct {
  uint32_t magic;
  uint32_t valid;                            // bit per slot: the slot holds a calibration
  uint32_t on_sd;                            // bit per slot: the card has it
  uint8_t  copy;                             // slot held in the flash copy, CAL_NO_COPY for none
  uint8_t  pad[3];
  uint32_t sum[SAVEAREA_MAX];                // properties_t checksum of each slot
  uint8_t  hdr[SAVEAREA_MAX][CAL_HDR_SIZE];  // properties_t up to _reserved
  uint32_t checksum;
} cal_index_t;

_Static_assert(SAVEAREA_MAX <= 31, "one bit per slot, and 31 means none in the backup registers");
_Static_assert(CAL_HDR_SIZE % 4 == 0, "headers stay aligned for get_properties()");
_Static_assert(sizeof(cal_index_t) <= CAL_INDEX_SIZE, "index fits its flash page");
_Static_assert(sizeof(cal_index_t) + sizeof(FATFS) + sizeof(FIL) <= SPI_BUFFER_SIZE * sizeof(pixel_t),
               "new index and the card's buffers share spi_buffer");

static bool cal_sd_on = false;

void caldata_sd_enable(void) { cal_sd_on = true; }

static const cal_index_t *cal_index(void) {
  const cal_index_t *x = (const cal_index_t *)CAL_INDEX_ADDR;
  if (x->magic != CAL_INDEX_MAGIC || checksum(x, sizeof *x - sizeof x->checksum) != x->checksum) return NULL;
  return x;
}

static bool props_ok(const properties_t *p, uint32_t sum) {
  return p->magic == PROPERTIES_MAGIC && p->checksum == sum &&
         checksum(p, sizeof *p - sizeof p->checksum) == p->checksum;
}

//------------------------------------------------------------------------------
// Card access
//------------------------------------------------------------------------------
static void cal_sd_name(char *n, uint32_t id) {   // DIPPER/SLOTnn.CAL
  strcpy(n, CAL_SD_DIR "/SLOT00.CAL");
  n[sizeof CAL_SD_DIR + 4] = '0' + id / 10;
  n[sizeof CAL_SD_DIR + 5] = '0' + id % 10;
}

static bool cal_sd_mount(void) {
  if (!cal_sd_on) return false;
  lcd_bulk_finish();                         // the card's buffers overlap the screen's
  return f_mount(fs_volume, "", 1) == FR_OK;
}

static bool cal_sd_write(uint32_t id, const properties_t *p) {
  char name[24];
  UINT w = 0;
  if (!cal_sd_mount()) return false;
  f_mkdir(CAL_SD_DIR);                       // fine if it is already there
  cal_sd_name(name, id);
  if (f_open(fs_file, name, FA_CREATE_ALWAYS | FA_WRITE) != FR_OK) return false;
  f_write(fs_file, p, sizeof(properties_t), &w);
  return f_close(fs_file) == FR_OK && w == sizeof(properties_t);
}

// Into current_props
static bool cal_sd_read(uint32_t id) {
  char name[24];
  UINT r = 0;
  if (!cal_sd_mount()) return false;
  cal_sd_name(name, id);
  if (f_open(fs_file, name, FA_READ) != FR_OK) return false;
  bool ok = f_size(fs_file) == sizeof(properties_t) &&
            f_read(fs_file, &current_props, sizeof(properties_t), &r) == FR_OK && r == sizeof(properties_t);
  f_close(fs_file);
  return ok;
}

//------------------------------------------------------------------------------
// Index
//------------------------------------------------------------------------------
// A copy of the index to change, at the start of spi_buffer (not drawn into
// meanwhile: see the top of this file)
static cal_index_t *cal_index_edit(void) {
  lcd_bulk_finish();
  cal_index_t *n = (cal_index_t *)spi_buffer;
  const cal_index_t *x = cal_index();
  if (x) memcpy(n, x, sizeof *n);
  else { memset(n, 0, sizeof *n); n->copy = CAL_NO_COPY; }
  return n;
}

static void cal_index_write(cal_index_t *n) {
  n->magic = CAL_INDEX_MAGIC;
  n->checksum = checksum(n, sizeof *n - sizeof n->checksum);
  flash_program_half_word_buffer((uint16_t *)CAL_INDEX_ADDR, (uint16_t *)n, sizeof *n);
}

//------------------------------------------------------------------------------
// Slot API
//------------------------------------------------------------------------------
int caldata_save(uint32_t id) {
  if (id >= SAVEAREA_MAX)
    return -1;
  uint32_t bit = 1u << id;

  // Apply magic word and calculate checksum
  current_props.magic = PROPERTIES_MAGIC;
  current_props.checksum = checksum(&current_props, sizeof current_props - sizeof current_props.checksum);

  bool sd = cal_sd_write(id, &current_props);
  flash_program_half_word_buffer((uint16_t *)CAL_COPY_ADDR, (uint16_t *)&current_props, sizeof(properties_t));

  cal_index_t *n = cal_index_edit();
  // The slot the flash copy held until now is gone unless the card has it
  if (n->copy < SAVEAREA_MAX && n->copy != id && !(n->on_sd & (1u << n->copy)))
    n->valid &= ~(1u << n->copy);
  memcpy(n->hdr[id], &current_props, CAL_HDR_SIZE);
  n->sum[id] = current_props.checksum;
  n->valid |= bit;
  if (sd) n->on_sd |= bit; else n->on_sd &= ~bit;
  n->copy = id;
  cal_index_write(n);

  lastsaveid = id;
  return 0;
}

// Only the fields before _reserved are valid (see nanovna.h)
const properties_t *get_properties(uint32_t id) {
  if (id >= SAVEAREA_MAX)
    return NULL;
  const cal_index_t *x = cal_index();
  if (x == NULL || !(x->valid & (1u << id)))
    return NULL;
  return (const properties_t *)x->hdr[id];
}

int caldata_recall(uint32_t id) {
  lastsaveid = NO_SAVE_SLOT;
  if (id == NO_SAVE_SLOT)
    return 0;
  const cal_index_t *x = cal_index();
  if (id >= SAVEAREA_MAX || x == NULL || !(x->valid & (1u << id)))
    return 1;
  const properties_t *copy = (const properties_t *)CAL_COPY_ADDR;
  if (x->copy == id && props_ok(copy, x->sum[id]))
    memcpy(&current_props, copy, sizeof(properties_t));
  else if (!cal_sd_read(id) || !props_ok(&current_props, x->sum[id])) {
    // No card, or not this calibration on it. Keep the slot's sweep settings,
    // but measure uncalibrated rather than with someone else's error terms.
    memcpy(&current_props, x->hdr[id], CAL_HDR_SIZE);
    memset(current_props._reserved, 0, sizeof current_props._reserved);
    current_props._cal_status = 0;
    return 1;
  }
  lastsaveid = id;
  return 0;
}

// The slot in the flash copy (the last one saved), or -1
int caldata_last_saved(void) {
  const cal_index_t *x = cal_index();
  return x && x->copy < SAVEAREA_MAX && (x->valid & (1u << x->copy)) ? x->copy : -1;
}

// Copy to the card the slot that only flash has (it was saved with no card).
// Returns how many slots the card has, -1 with no card.
int caldata_sd_sync(void) {
  const cal_index_t *x = cal_index();
  if (!cal_sd_mount()) return -1;
  if (x == NULL) return 0;
  uint32_t on_sd = x->on_sd;
  uint8_t c = x->copy;
  const properties_t *copy = (const properties_t *)CAL_COPY_ADDR;
  if (c < SAVEAREA_MAX && (x->valid & (1u << c)) && !(on_sd & (1u << c)) && props_ok(copy, x->sum[c]) &&
      cal_sd_write(c, copy)) {
    cal_index_t *n = cal_index_edit();
    n->on_sd |= 1u << c;
    cal_index_write(n);
    on_sd |= 1u << c;
  }
  return __builtin_popcount(x->valid & on_sd);
}

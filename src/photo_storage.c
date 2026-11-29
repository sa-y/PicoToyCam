#include "photo_storage.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_config.h"
#include "cam_ov5642.h"
#include "f_util.h"
#include "ff.h"
#include "pico/stdlib.h"

_Static_assert(PHOTO_MAX_FILES_PER_DIR >= 1u &&
                   PHOTO_MAX_FILES_PER_DIR <= PHOTO_MAX_INDEX,
               "PHOTO_MAX_FILES_PER_DIR must be in 1..PHOTO_MAX_INDEX");
_Static_assert(PHOTO_MAX_DIR_PARTS >= 1u && PHOTO_MAX_DIR_PARTS <= 99u,
               "PHOTO_MAX_DIR_PARTS must be in 1..99");

#define PHOTO_DCIM_PATH "/" PHOTO_DCIM_DIR
#define PHOTO_PREFIX_LEN (sizeof(PHOTO_PREFIX) - 1u)
#define PHOTO_EXT_LEN (sizeof(PHOTO_EXT) - 1u)
#define PHOTO_FILENAME_LEN (PHOTO_PREFIX_LEN + PHOTO_INDEX_DIGITS + PHOTO_EXT_LEN)
#define PHOTO_DATE_BASE_BUF_SIZE 16u
#define PHOTO_DIR_PATH_BUF_SIZE 48u
#define PHOTO_FILE_PATH_BUF_SIZE 64u
#define SD_REMOUNT_DELAY_MS 50
#define PHOTO_MAX_FOLDERS_SCAN 256u

static FATFS g_fs;
static photo_folder_info_t g_folder_scan_buf[PHOTO_MAX_FOLDERS_SCAN];
static photo_file_info_t g_photo_scan_buf[PHOTO_MAX_FILES_PER_DIR];

static bool ascii_iequals_n(const char *a, const char *b, size_t len) {
  for (size_t i = 0; i < len; i++) {
    if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i])) {
      return false;
    }
  }
  return true;
}

static bool photo_date_equals(const photo_date_t *a, const photo_date_t *b) {
  if (!a->valid && !b->valid) {
    return true;
  }
  if (a->valid != b->valid) {
    return false;
  }
  return a->year == b->year && a->month == b->month && a->day == b->day;
}

static void format_date_base(char *buf, size_t size, const photo_date_t *date) {
  if (date != NULL && date->valid && date->year <= 9999u && date->month >= 1u &&
      date->month <= 12u && date->day >= 1u && date->day <= 31u) {
    snprintf(buf, size, "%04u%02u%02u", (unsigned)date->year,
             (unsigned)date->month, (unsigned)date->day);
  } else {
    snprintf(buf, size, "%s", PHOTO_FALLBACK_DATE_DIR);
  }
}

static void format_date_dir_path(char *buf, size_t size, const char *date_base,
                                 uint32_t part) {
  if (part <= 1u) {
    snprintf(buf, size, "/%s/%s", PHOTO_DCIM_DIR, date_base);
  } else {
    snprintf(buf, size, "/%s/%s_%02lu", PHOTO_DCIM_DIR, date_base,
             (unsigned long)part);
  }
}

static void format_photo_file_path(char *buf, size_t size, const char *dir_path,
                                   uint32_t index) {
  snprintf(buf, size, "%s/%s%0*lu%s", dir_path, PHOTO_PREFIX,
           (int)PHOTO_INDEX_DIGITS, (unsigned long)index, PHOTO_EXT);
}

static bool parse_date_dir_part(const char *fname, const char *date_base,
                                uint32_t *out_part) {
  size_t base_len = strlen(date_base);
  size_t fname_len = strlen(fname);

  if (fname_len == base_len && ascii_iequals_n(fname, date_base, base_len)) {
    *out_part = 1u;
    return true;
  }

  if (fname_len == base_len + 3u &&
      ascii_iequals_n(fname, date_base, base_len) && fname[base_len] == '_' &&
      isdigit((unsigned char)fname[base_len + 1u]) &&
      isdigit((unsigned char)fname[base_len + 2u])) {
    uint32_t val = (uint32_t)(fname[base_len + 1u] - '0') * 10u +
                   (uint32_t)(fname[base_len + 2u] - '0');
    if (val >= 2u && val <= PHOTO_MAX_DIR_PARTS) {
      *out_part = val;
      return true;
    }
  }

  return false;
}

static bool parse_photo_index(const char *fname, uint32_t *out_idx) {
  if (strlen(fname) != PHOTO_FILENAME_LEN) {
    return false;
  }
  if (!ascii_iequals_n(fname, PHOTO_PREFIX, PHOTO_PREFIX_LEN) ||
      !ascii_iequals_n(fname + PHOTO_PREFIX_LEN + PHOTO_INDEX_DIGITS, PHOTO_EXT,
                       PHOTO_EXT_LEN)) {
    return false;
  }

  const char *digits = fname + PHOTO_PREFIX_LEN;
  uint32_t val = 0;
  for (size_t i = 0; i < PHOTO_INDEX_DIGITS; i++) {
    if (!isdigit((unsigned char)digits[i])) {
      return false;
    }
    val = (val * 10u) + (uint32_t)(digits[i] - '0');
  }

  if (val < 1u || val > PHOTO_MAX_INDEX) {
    return false;
  }

  *out_idx = val;
  return true;
}

static bool ensure_directory(const char *path) {
  FRESULT fr = f_mkdir(path);
  if (fr == FR_OK) {
    return true;
  }
  if (fr == FR_EXIST) {
    FILINFO fno;
    FRESULT stat_fr = f_stat(path, &fno);
    if (stat_fr == FR_OK && (fno.fattrib & AM_DIR) != 0) {
      return true;
    }
    printf("Path %s exists but is not a directory (stat=%s/%d).\n", path,
           FRESULT_str(stat_fr), stat_fr);
    return false;
  }
  printf("f_mkdir(%s) failed: %s (%d)\n", path, FRESULT_str(fr), fr);
  return false;
}

static bool fatfs_write_cb(const uint8_t *data, size_t len, void *ctx) {
  FIL *fil = (FIL *)ctx;
  UINT bw = 0;
  FRESULT fr = f_write(fil, data, (UINT)len, &bw);
  if (fr != FR_OK || bw != (UINT)len) {
    printf("SD write error: %s (%d), bw=%u/%u\n", FRESULT_str(fr), fr, bw,
           (unsigned)len);
    return false;
  }
  return true;
}

void photo_storage_state_init(photo_storage_state_t *state) {
  if (state != NULL) {
    memset(state, 0, sizeof(*state));
  }
}

void photo_storage_format_next_path(const photo_storage_state_t *state,
                                    char *buf, size_t size) {
  if (buf == NULL || size == 0u) {
    return;
  }
  if (state == NULL || !state->initialized) {
    buf[0] = '\0';
    return;
  }

  char date_base[PHOTO_DATE_BASE_BUF_SIZE];
  char dir_path[PHOTO_DIR_PATH_BUF_SIZE];
  format_date_base(date_base, sizeof(date_base), &state->date);
  format_date_dir_path(dir_path, sizeof(dir_path), date_base, state->dir_part);
  format_photo_file_path(buf, size, dir_path, state->photo_index);
}

bool photo_storage_mount(void) {
  FRESULT fr = f_mount(&g_fs, "", 1);
  if (fr != FR_OK) {
    printf("f_mount failed: %s (%d)\n", FRESULT_str(fr), fr);
    return false;
  }
  return true;
}

bool photo_storage_remount(void) {
  f_mount(NULL, "", 0);
  sleep_ms(SD_REMOUNT_DELAY_MS);
  FRESULT fr = f_mount(&g_fs, "", 1);
  if (fr != FR_OK) {
    printf("SD remount failed: %s (%d)\n", FRESULT_str(fr), fr);
    return false;
  }
  printf("microSD remounted.\n");
  return true;
}

photo_index_result_t photo_storage_prepare_date(photo_storage_state_t *state,
                                                const photo_date_t *date) {
  if (state == NULL || date == NULL) {
    return PHOTO_INDEX_IO_ERROR;
  }

  state->initialized = false;

  char date_base[PHOTO_DATE_BASE_BUF_SIZE];
  format_date_base(date_base, sizeof(date_base), date);

  DIR dir;
  FILINFO fno;
  FRESULT fr = f_opendir(&dir, PHOTO_DCIM_PATH);
  if (fr == FR_NO_PATH || fr == FR_NO_FILE) {
    state->date = *date;
    state->dir_part = 1u;
    state->photo_index = 1u;
    state->initialized = true;
    return PHOTO_INDEX_OK;
  }
  if (fr != FR_OK) {
    printf("f_opendir(%s) failed: %s (%d)\n", PHOTO_DCIM_PATH, FRESULT_str(fr),
           fr);
    return PHOTO_INDEX_IO_ERROR;
  }

  uint32_t max_part = 0u;
  while (true) {
    fr = f_readdir(&dir, &fno);
    if (fr != FR_OK) {
      printf("f_readdir(%s) failed: %s (%d)\n", PHOTO_DCIM_PATH,
             FRESULT_str(fr), fr);
      f_closedir(&dir);
      return PHOTO_INDEX_IO_ERROR;
    }
    if (fno.fname[0] == '\0') {
      break;
    }
    if ((fno.fattrib & AM_DIR) == 0) {
      continue;
    }

    uint32_t part = 0u;
    if (parse_date_dir_part(fno.fname, date_base, &part) && part > max_part) {
      max_part = part;
    }
  }
  f_closedir(&dir);

  if (max_part == 0u) {
    state->date = *date;
    state->dir_part = 1u;
    state->photo_index = 1u;
    state->initialized = true;
    return PHOTO_INDEX_OK;
  }

  char dir_path[PHOTO_DIR_PATH_BUF_SIZE];
  format_date_dir_path(dir_path, sizeof(dir_path), date_base, max_part);

  fr = f_opendir(&dir, dir_path);
  if (fr != FR_OK) {
    printf("f_opendir(%s) failed: %s (%d)\n", dir_path, FRESULT_str(fr), fr);
    return PHOTO_INDEX_IO_ERROR;
  }

  uint32_t max_idx = 0u;
  while (true) {
    fr = f_readdir(&dir, &fno);
    if (fr != FR_OK) {
      printf("f_readdir(%s) failed: %s (%d)\n", dir_path, FRESULT_str(fr), fr);
      f_closedir(&dir);
      return PHOTO_INDEX_IO_ERROR;
    }
    if (fno.fname[0] == '\0') {
      break;
    }
    if ((fno.fattrib & AM_DIR) != 0) {
      continue;
    }

    uint32_t idx = 0u;
    if (parse_photo_index(fno.fname, &idx) && idx > max_idx) {
      max_idx = idx;
    }
  }
  f_closedir(&dir);

  if (max_idx < PHOTO_MAX_FILES_PER_DIR) {
    state->dir_part = max_part;
    state->photo_index = max_idx + 1u;
  } else {
    if (max_part >= PHOTO_MAX_DIR_PARTS) {
      return PHOTO_INDEX_FULL;
    }
    state->dir_part = max_part + 1u;
    state->photo_index = 1u;
  }

  state->date = *date;
  state->initialized = true;
  return PHOTO_INDEX_OK;
}

photo_save_result_t photo_storage_save_capture(photo_storage_state_t *state,
                                               const photo_date_t *date) {
  if (state == NULL || date == NULL) {
    return PHOTO_SAVE_ERR_STORAGE;
  }

  if (!state->initialized || !photo_date_equals(&state->date, date) ||
      state->dir_part == 0u || state->dir_part > PHOTO_MAX_DIR_PARTS ||
      state->photo_index == 0u ||
      state->photo_index > PHOTO_MAX_FILES_PER_DIR) {
    photo_index_result_t idx_res = photo_storage_prepare_date(state, date);
    if (idx_res == PHOTO_INDEX_FULL) {
      printf("Error: SD card photo index full for date.\n");
      return PHOTO_SAVE_ERR_FULL;
    }
    if (idx_res != PHOTO_INDEX_OK) {
      (void)photo_storage_remount();
      state->initialized = false;
      return PHOTO_SAVE_ERR_STORAGE;
    }
  }

  char date_base[PHOTO_DATE_BASE_BUF_SIZE];
  char dir_path[PHOTO_DIR_PATH_BUF_SIZE];
  char filepath[PHOTO_FILE_PATH_BUF_SIZE];
  FIL fil;
  FRESULT fr = FR_EXIST;

  format_date_base(date_base, sizeof(date_base), &state->date);

  /* Try current slot; if the file already exists, rescan and retry once */
  for (int attempt = 0; attempt < 2; attempt++) {
    format_date_dir_path(dir_path, sizeof(dir_path), date_base,
                         state->dir_part);
    if (!ensure_directory(PHOTO_DCIM_PATH) || !ensure_directory(dir_path)) {
      (void)photo_storage_remount();
      state->initialized = false;
      return PHOTO_SAVE_ERR_STORAGE;
    }

    format_photo_file_path(filepath, sizeof(filepath), dir_path,
                           state->photo_index);
    fr = f_open(&fil, filepath, FA_CREATE_NEW | FA_WRITE);
    if (fr != FR_EXIST) {
      break;
    }

    photo_index_result_t idx_res = photo_storage_prepare_date(state, date);
    if (idx_res == PHOTO_INDEX_FULL) {
      printf("Error: No free photo index available.\n");
      return PHOTO_SAVE_ERR_FULL;
    }
    if (idx_res != PHOTO_INDEX_OK) {
      (void)photo_storage_remount();
      state->initialized = false;
      return PHOTO_SAVE_ERR_STORAGE;
    }
  }

  if (fr != FR_OK) {
    printf("f_open(%s) failed: %s (%d)\n", filepath, FRESULT_str(fr), fr);
    (void)photo_storage_remount();
    state->initialized = false;
    return PHOTO_SAVE_ERR_STORAGE;
  }

  uint32_t bytes_written = 0;
  arducam_capture_status_t cap_status =
      arducam_ov5642_capture(fatfs_write_cb, &fil, &bytes_written);

  FRESULT close_fr = f_close(&fil);
  if (close_fr != FR_OK) {
    printf("f_close(%s) failed: %s (%d)\n", filepath, FRESULT_str(close_fr),
           close_fr);
  }

  if (cap_status != ARDUCAM_CAPTURE_OK || close_fr != FR_OK) {
    f_unlink(filepath);
    if (cap_status == ARDUCAM_CAPTURE_ERR_WRITE || close_fr != FR_OK) {
      (void)photo_storage_remount();
      state->initialized = false;
      return PHOTO_SAVE_ERR_STORAGE;
    }
    return PHOTO_SAVE_ERR_CAMERA;
  }

  printf("Saved %s (%lu bytes)\n", filepath, (unsigned long)bytes_written);
  if (state->photo_index < PHOTO_MAX_FILES_PER_DIR) {
    state->photo_index++;
  } else if (state->dir_part < PHOTO_MAX_DIR_PARTS) {
    state->dir_part++;
    state->photo_index = 1u;
  } else {
    state->initialized = false;
  }
  return PHOTO_SAVE_OK;
}

static uint32_t folder_part_from_name(const char *name) {
  if (strlen(name) <= 8u) {
    return 1u;
  }
  return (uint32_t)(name[9] - '0') * 10u + (uint32_t)(name[10] - '0');
}

static int cmp_folder_desc(const void *a, const void *b) {
  const photo_folder_info_t *fa = (const photo_folder_info_t *)a;
  const photo_folder_info_t *fb = (const photo_folder_info_t *)b;
  int date_cmp = strncmp(fb->name, fa->name, 8u);
  if (date_cmp != 0) {
    return date_cmp;
  }
  uint32_t pa = folder_part_from_name(fa->name);
  uint32_t pb = folder_part_from_name(fb->name);
  if (pb > pa) {
    return 1;
  }
  if (pb < pa) {
    return -1;
  }
  return 0;
}

static int cmp_photo_asc(const void *a, const void *b) {
  const photo_file_info_t *pa = (const photo_file_info_t *)a;
  const photo_file_info_t *pb = (const photo_file_info_t *)b;
  if (pa->index < pb->index) {
    return -1;
  }
  if (pa->index > pb->index) {
    return 1;
  }
  return 0;
}

static int cmp_photo_desc(const void *a, const void *b) {
  return cmp_photo_asc(b, a);
}

bool photo_storage_is_valid_folder_name(const char *name) {
  if (name == NULL) {
    return false;
  }
  size_t len = strlen(name);
  if (len != 8u && len != 11u) {
    return false;
  }
  for (size_t i = 0; i < 8u; i++) {
    if (!isdigit((unsigned char)name[i])) {
      return false;
    }
  }
  if (len == 8u) {
    return true;
  }
  if (name[8] != '_' || !isdigit((unsigned char)name[9]) ||
      !isdigit((unsigned char)name[10])) {
    return false;
  }
  uint32_t part = folder_part_from_name(name);
  return part >= 2u && part <= PHOTO_MAX_DIR_PARTS;
}

bool photo_storage_is_valid_photo_name(const char *name) {
  if (name == NULL) {
    return false;
  }
  uint32_t idx = 0;
  return parse_photo_index(name, &idx);
}

bool photo_storage_build_photo_path(const char *folder, const char *filename,
                                    char *out_path, size_t size) {
  if (out_path == NULL || size == 0u) {
    return false;
  }
  out_path[0] = '\0';
  if (!photo_storage_is_valid_folder_name(folder) ||
      !photo_storage_is_valid_photo_name(filename)) {
    return false;
  }
  int n = snprintf(out_path, size, "/%s/%s/%s", PHOTO_DCIM_DIR, folder,
                   filename);
  return n > 0 && (size_t)n < size;
}

void photo_storage_format_photo_name(uint16_t index, char *buf, size_t size) {
  if (buf == NULL || size == 0u) {
    return;
  }
  snprintf(buf, size, "%s%0*u%s", PHOTO_PREFIX, (int)PHOTO_INDEX_DIGITS,
           (unsigned)index, PHOTO_EXT);
}

void photo_storage_format_fat_datetime(uint16_t fdate, uint16_t ftime,
                                       char *buf, size_t size) {
  if (buf == NULL || size == 0u) {
    return;
  }
  if (fdate == 0u) {
    buf[0] = '\0';
    return;
  }
  unsigned year = ((unsigned)(fdate >> 9) & 0x7Fu) + 1980u;
  unsigned month = (unsigned)(fdate >> 5) & 0x0Fu;
  unsigned day = (unsigned)fdate & 0x1Fu;
  unsigned hour = (unsigned)(ftime >> 11) & 0x1Fu;
  unsigned min = (unsigned)(ftime >> 5) & 0x3Fu;
  unsigned sec = ((unsigned)ftime & 0x1Fu) * 2u;

  if (month < 1u || month > 12u || day < 1u || day > 31u || hour > 23u ||
      min > 59u || sec > 59u) {
    buf[0] = '\0';
    return;
  }

  snprintf(buf, size, "%04u-%02u-%02u %02u:%02u:%02u", year, month, day, hour,
           min, sec);
}

bool photo_storage_list_folders(photo_folder_info_t *out, size_t max_count,
                                size_t *out_count) {
  if (out_count != NULL) {
    *out_count = 0u;
  }

  DIR dir;
  FILINFO fno;
  FRESULT fr = f_opendir(&dir, PHOTO_DCIM_PATH);
  if (fr == FR_NO_PATH || fr == FR_NO_FILE) {
    return true;
  }
  if (fr != FR_OK) {
    printf("f_opendir(%s) failed: %s (%d)\n", PHOTO_DCIM_PATH, FRESULT_str(fr),
           fr);
    return false;
  }

  size_t found = 0u;
  while (found < PHOTO_MAX_FOLDERS_SCAN) {
    fr = f_readdir(&dir, &fno);
    if (fr != FR_OK) {
      printf("f_readdir(%s) failed: %s (%d)\n", PHOTO_DCIM_PATH,
             FRESULT_str(fr), fr);
      f_closedir(&dir);
      return false;
    }
    if (fno.fname[0] == '\0') {
      break;
    }
    if ((fno.fattrib & AM_DIR) == 0) {
      continue;
    }
    if (!photo_storage_is_valid_folder_name(fno.fname)) {
      continue;
    }
    snprintf(g_folder_scan_buf[found].name,
             sizeof(g_folder_scan_buf[found].name), "%s", fno.fname);
    found++;
  }
  f_closedir(&dir);

  if (found > 1u) {
    qsort(g_folder_scan_buf, found, sizeof(g_folder_scan_buf[0]),
          cmp_folder_desc);
  }

  size_t copy_count = (out != NULL && max_count > 0u)
                          ? (found < max_count ? found : max_count)
                          : 0u;
  if (copy_count > 0u) {
    memcpy(out, g_folder_scan_buf, copy_count * sizeof(out[0]));
  }
  if (out_count != NULL) {
    *out_count = copy_count;
  }
  return true;
}

bool photo_storage_list_photos(const char *folder, uint32_t offset,
                               uint32_t limit, bool desc,
                               photo_file_info_t *out, size_t *out_count,
                               uint32_t *out_total) {
  if (out_count != NULL) {
    *out_count = 0u;
  }
  if (out_total != NULL) {
    *out_total = 0u;
  }
  if (!photo_storage_is_valid_folder_name(folder)) {
    return false;
  }

  char dir_path[PHOTO_DIR_PATH_BUF_SIZE];
  snprintf(dir_path, sizeof(dir_path), "/%s/%s", PHOTO_DCIM_DIR, folder);

  DIR dir;
  FILINFO fno;
  FRESULT fr = f_opendir(&dir, dir_path);
  if (fr != FR_OK) {
    if (fr != FR_NO_PATH && fr != FR_NO_FILE) {
      printf("f_opendir(%s) failed: %s (%d)\n", dir_path, FRESULT_str(fr), fr);
    }
    return false;
  }

  size_t total = 0u;
  while (total < PHOTO_MAX_FILES_PER_DIR) {
    fr = f_readdir(&dir, &fno);
    if (fr != FR_OK) {
      printf("f_readdir(%s) failed: %s (%d)\n", dir_path, FRESULT_str(fr), fr);
      f_closedir(&dir);
      return false;
    }
    if (fno.fname[0] == '\0') {
      break;
    }
    if ((fno.fattrib & AM_DIR) != 0) {
      continue;
    }

    uint32_t idx = 0u;
    if (!parse_photo_index(fno.fname, &idx)) {
      continue;
    }
    g_photo_scan_buf[total].index = (uint16_t)idx;
    g_photo_scan_buf[total].size = (uint32_t)fno.fsize;
    g_photo_scan_buf[total].fdate = fno.fdate;
    g_photo_scan_buf[total].ftime = fno.ftime;
    total++;
  }
  f_closedir(&dir);

  if (total > 1u) {
    qsort(g_photo_scan_buf, total, sizeof(g_photo_scan_buf[0]),
          desc ? cmp_photo_desc : cmp_photo_asc);
  }

  if (out_total != NULL) {
    *out_total = (uint32_t)total;
  }

  size_t copied = 0u;
  if (out != NULL && limit > 0u && offset < (uint32_t)total) {
    uint32_t avail = (uint32_t)total - offset;
    copied = (size_t)(avail < limit ? avail : limit);
    memcpy(out, &g_photo_scan_buf[offset], copied * sizeof(out[0]));
  }
  if (out_count != NULL) {
    *out_count = copied;
  }
  return true;
}

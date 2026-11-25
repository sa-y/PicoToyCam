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

#define PHOTO_PREFIX_LEN (sizeof(PHOTO_PREFIX) - 1u)
#define PHOTO_EXT_LEN (sizeof(PHOTO_EXT) - 1u)
#define PHOTO_FILENAME_LEN (PHOTO_PREFIX_LEN + PHOTO_INDEX_DIGITS + PHOTO_EXT_LEN)
#define PHOTO_FILENAME_BUF_SIZE (PHOTO_FILENAME_LEN + 1u)
#define SD_REMOUNT_DELAY_MS 50

static FATFS g_fs;

static inline void bitmap_set(uint8_t *bitmap, uint32_t idx) {
  bitmap[idx >> 3] |= (uint8_t)(1u << (idx & 7u));
}

static inline bool bitmap_is_set(const uint8_t *bitmap, uint32_t idx) {
  return (bitmap[idx >> 3] & (uint8_t)(1u << (idx & 7u))) != 0;
}

static bool ascii_iequals_n(const char *a, const char *b, size_t len) {
  for (size_t i = 0; i < len; i++) {
    if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i])) {
      return false;
    }
  }
  return true;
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

  if (val < 1u || val > MAX_PHOTO_INDEX) {
    return false;
  }

  *out_idx = val;
  return true;
}

static void format_photo_filename(char *buf, size_t size, uint32_t index) {
  snprintf(buf, size, "%s%0*lu%s", PHOTO_PREFIX, (int)PHOTO_INDEX_DIGITS,
           (unsigned long)index, PHOTO_EXT);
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

photo_index_result_t photo_storage_find_next_index(uint32_t *out_index) {
  if (out_index == NULL) {
    return PHOTO_INDEX_IO_ERROR;
  }
  *out_index = 0;

  /* Bitset for indices 1..MAX_PHOTO_INDEX */
  static uint8_t used_bitmap[(MAX_PHOTO_INDEX + 8u) / 8u];
  memset(used_bitmap, 0, sizeof(used_bitmap));

  DIR dir;
  FILINFO fno;
  uint32_t max_idx = 0;

  FRESULT fr = f_opendir(&dir, "/");
  if (fr != FR_OK) {
    printf("f_opendir(/) failed: %s (%d)\n", FRESULT_str(fr), fr);
    return PHOTO_INDEX_IO_ERROR;
  }

  while (true) {
    fr = f_readdir(&dir, &fno);
    if (fr != FR_OK) {
      printf("f_readdir(/) failed: %s (%d)\n", FRESULT_str(fr), fr);
      f_closedir(&dir);
      return PHOTO_INDEX_IO_ERROR;
    }
    if (fno.fname[0] == '\0') {
      break;
    }
    if (fno.fattrib & AM_DIR) {
      continue;
    }

    uint32_t idx = 0;
    if (parse_photo_index(fno.fname, &idx)) {
      bitmap_set(used_bitmap, idx);
      if (idx > max_idx) {
        max_idx = idx;
      }
    }
  }

  f_closedir(&dir);

  /* Prefer continuing right after the highest existing index */
  if (max_idx < MAX_PHOTO_INDEX) {
    *out_index = max_idx + 1u;
    return PHOTO_INDEX_OK;
  }

  /* If MAX_PHOTO_INDEX exists, find the lowest unused index without overwriting */
  for (uint32_t idx = 1u; idx <= MAX_PHOTO_INDEX; idx++) {
    if (!bitmap_is_set(used_bitmap, idx)) {
      *out_index = idx;
      return PHOTO_INDEX_OK;
    }
  }

  return PHOTO_INDEX_FULL;
}

photo_save_result_t photo_storage_save_capture(uint32_t *photo_index) {
  if (photo_index == NULL) {
    return PHOTO_SAVE_ERR_STORAGE;
  }

  if (*photo_index == 0 || *photo_index > MAX_PHOTO_INDEX) {
    photo_index_result_t idx_res = photo_storage_find_next_index(photo_index);
    if (idx_res == PHOTO_INDEX_FULL) {
      printf("Error: SD card photo index full (1..%u exist).\n",
             MAX_PHOTO_INDEX);
      return PHOTO_SAVE_ERR_FULL;
    }
    if (idx_res != PHOTO_INDEX_OK) {
      (void)photo_storage_remount();
      return PHOTO_SAVE_ERR_STORAGE;
    }
  }

  char filename[PHOTO_FILENAME_BUF_SIZE];
  FIL fil;
  FRESULT fr = FR_EXIST;

  /* Try current index; if the file already exists, rescan for a free slot */
  for (int attempt = 0; attempt < 2; attempt++) {
    format_photo_filename(filename, sizeof(filename), *photo_index);
    fr = f_open(&fil, filename, FA_CREATE_NEW | FA_WRITE);
    if (fr != FR_EXIST) {
      break;
    }
    photo_index_result_t idx_res = photo_storage_find_next_index(photo_index);
    if (idx_res == PHOTO_INDEX_FULL) {
      printf("Error: No free photo index available (1..%u).\n",
             MAX_PHOTO_INDEX);
      return PHOTO_SAVE_ERR_FULL;
    }
    if (idx_res != PHOTO_INDEX_OK) {
      (void)photo_storage_remount();
      return PHOTO_SAVE_ERR_STORAGE;
    }
  }

  if (fr != FR_OK) {
    printf("f_open(%s) failed: %s (%d)\n", filename, FRESULT_str(fr), fr);
    (void)photo_storage_remount();
    return PHOTO_SAVE_ERR_STORAGE;
  }

  uint32_t bytes_written = 0;
  arducam_capture_status_t cap_status =
      arducam_ov5642_capture(fatfs_write_cb, &fil, &bytes_written);

  FRESULT close_fr = f_close(&fil);
  if (close_fr != FR_OK) {
    printf("f_close(%s) failed: %s (%d)\n", filename, FRESULT_str(close_fr),
           close_fr);
  }

  if (cap_status != ARDUCAM_CAPTURE_OK || close_fr != FR_OK) {
    f_unlink(filename);
    if (cap_status == ARDUCAM_CAPTURE_ERR_WRITE || close_fr != FR_OK) {
      (void)photo_storage_remount();
      return PHOTO_SAVE_ERR_STORAGE;
    }
    return PHOTO_SAVE_ERR_CAMERA;
  }

  printf("Saved %s (%lu bytes)\n", filename, (unsigned long)bytes_written);
  *photo_index = (*photo_index < MAX_PHOTO_INDEX) ? (*photo_index + 1u) : 0u;
  return PHOTO_SAVE_OK;
}

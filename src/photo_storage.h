#ifndef PHOTO_STORAGE_H
#define PHOTO_STORAGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
  PHOTO_INDEX_OK = 0,
  PHOTO_INDEX_FULL,
  PHOTO_INDEX_IO_ERROR,
} photo_index_result_t;

typedef enum {
  PHOTO_SAVE_OK = 0,
  PHOTO_SAVE_ERR_STORAGE,
  PHOTO_SAVE_ERR_CAMERA,
  PHOTO_SAVE_ERR_FULL,
} photo_save_result_t;

typedef struct {
  uint16_t year;
  uint8_t month;
  uint8_t day;
  bool valid;
} photo_date_t;

typedef struct {
  photo_date_t date;
  uint32_t dir_part;    /* 1 => YYYYMMDD, 2..PHOTO_MAX_DIR_PARTS => YYYYMMDD_02.. */
  uint32_t photo_index; /* 1..PHOTO_MAX_FILES_PER_DIR */
  bool initialized;
} photo_storage_state_t;

/**
 * Initialize a photo_storage_state_t instance to an uninitialized state.
 */
void photo_storage_state_init(photo_storage_state_t *state);

/**
 * Mount the microSD card filesystem.
 * Returns true on success.
 */
bool photo_storage_mount(void);

/**
 * Unmount and remount the microSD card filesystem for recovery.
 * Returns true on success.
 */
bool photo_storage_remount(void);

/**
 * Scan /DCIM on the SD card for existing folders matching the given date and
 * compute the next unused folder part and photo index.
 */
photo_index_result_t photo_storage_prepare_date(photo_storage_state_t *state,
                                                const photo_date_t *date);

/**
 * Capture a frame from the camera and save it to the next available path under
 * /DCIM on the microSD card. Updates *state on success.
 */
photo_save_result_t photo_storage_save_capture(photo_storage_state_t *state,
                                               const photo_date_t *date);

/**
 * Format the next target file path represented by state into buf.
 * Writes an empty string if state is NULL or uninitialized.
 */
void photo_storage_format_next_path(const photo_storage_state_t *state,
                                    char *buf, size_t size);

#define PHOTO_FOLDER_NAME_MAX 16
#define PHOTO_FILE_NAME_MAX 16

typedef struct {
  char name[PHOTO_FOLDER_NAME_MAX];
} photo_folder_info_t;

typedef struct {
  uint16_t index;
  uint32_t size;
  uint16_t fdate;
  uint16_t ftime;
} photo_file_info_t;

/**
 * Validate that name strictly matches YYYYMMDD or YYYYMMDD_NN (02..99).
 */
bool photo_storage_is_valid_folder_name(const char *name);

/**
 * Validate that name strictly matches IMG_NNNN.JPG (case-insensitive).
 */
bool photo_storage_is_valid_photo_name(const char *name);

/**
 * Validate folder and filename, then format /DCIM/<folder>/<filename>.
 */
bool photo_storage_build_photo_path(const char *folder, const char *filename,
                                    char *out_path, size_t size);

/**
 * Format a photo filename (e.g. IMG_0001.JPG) from its 1-based index.
 */
void photo_storage_format_photo_name(uint16_t index, char *buf, size_t size);

/**
 * Format FAT fdate/ftime fields into "YYYY-MM-DD HH:MM:SS" (or "" if unset).
 */
void photo_storage_format_fat_datetime(uint16_t fdate, uint16_t ftime,
                                       char *buf, size_t size);

/**
 * Scan /DCIM for valid photo folders and return them sorted newest-first.
 */
bool photo_storage_list_folders(photo_folder_info_t *out, size_t max_count,
                                size_t *out_count);

/**
 * List photos in /DCIM/<folder> sorted by index (descending if desc is true),
 * returning the slice [offset, offset + limit).
 */
bool photo_storage_list_photos(const char *folder, uint32_t offset,
                               uint32_t limit, bool desc,
                               photo_file_info_t *out, size_t *out_count,
                               uint32_t *out_total);

#endif /* PHOTO_STORAGE_H */

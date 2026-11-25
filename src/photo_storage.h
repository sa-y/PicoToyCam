#ifndef PHOTO_STORAGE_H
#define PHOTO_STORAGE_H

#include <stdbool.h>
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
 * Scan the SD card root directory for existing photo files and compute the
 * next unused photo index (1..MAX_PHOTO_INDEX).
 */
photo_index_result_t photo_storage_find_next_index(uint32_t *out_index);

/**
 * Capture a frame from the camera and save it to the next available filename
 * on the microSD card. Updates *photo_index on success.
 */
photo_save_result_t photo_storage_save_capture(uint32_t *photo_index);

#endif /* PHOTO_STORAGE_H */

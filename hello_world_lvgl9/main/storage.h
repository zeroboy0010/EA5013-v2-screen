/**
 * @file storage.h
 * @brief SPIFFS flash storage for the uploaded photo.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/** POSIX mount point and the fixed image path (extension chosen at save time). */
#define STORAGE_MOUNT_POINT   "/spiffs"

/**
 * @brief Mount the SPIFFS "storage" partition at STORAGE_MOUNT_POINT,
 *        formatting it if needed.
 * @return true on success.
 */
bool storage_init(void);

/**
 * @brief Overwrite the saved photo with @p data, using @p ext ("jpg"/"png").
 *        Any previously saved photo (either extension) is removed first.
 * @param out_lv_path  receives the LVGL path to load (e.g. "S:/photo.png").
 * @param out_len      size of @p out_lv_path.
 * @return true on success.
 */
bool storage_save_photo(const void *data, size_t len, const char *ext,
                        char *out_lv_path, size_t out_len);

/**
 * @brief If a photo is already saved, return its LVGL path.
 * @param out_lv_path  receives the LVGL path (e.g. "S:/photo.jpg").
 * @param out_len      size of @p out_lv_path.
 * @return true if a saved photo exists.
 */
bool storage_get_saved_photo(char *out_lv_path, size_t out_len);

#ifdef __cplusplus
}
#endif

/**
 * @file photo_frame.h
 * @brief Full-screen photo view: shows a status message until an image is
 *        pushed, then displays uploaded JPEGs scaled to fit the screen.
 */
#pragma once

#include <stddef.h>
#include <stdbool.h>
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Build the photo-frame UI on the active screen.
 *        Must be called with the LVGL lock held.
 * @param disp  the LVGL display (used to read the screen resolution).
 */
void photo_frame_init(lv_display_t *disp);

/**
 * @brief Replace the shown status text (e.g. connection instructions).
 *        Thread-safe: takes the LVGL lock internally.
 */
void photo_frame_set_status(const char *text);

/**
 * @brief Display a decoded image from an LVGL file path (e.g. "S:/photo.png").
 *        The file is decoded by TJpgDec (jpg) or LodePNG (png) and fitted to
 *        the screen. Thread-safe: takes the LVGL lock internally.
 * @return true if the image decoded and is now shown.
 */
bool photo_frame_show_file(const char *lv_path);

/** @brief Maximum upload size accepted by the web server. */
#define PHOTO_FRAME_MAX_IMAGE_BYTES (1024 * 1024)

#ifdef __cplusplus
}
#endif

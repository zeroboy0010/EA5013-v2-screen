/**
 * @file display.h
 * @brief Bring up the RGB LCD panel and register it with LVGL v9.
 */
#pragma once

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialise the RGB panel + LVGL v9 (via esp_lvgl_port).
 *
 * @return Pointer to the default LVGL display, or NULL on failure.
 */
lv_display_t *display_init(void);

/**
 * @brief Take the LVGL lock before touching any LVGL API from another task.
 *        (esp_lvgl_port runs LVGL in its own task.)
 */
bool display_lock(uint32_t timeout_ms);

/** @brief Release the LVGL lock taken with display_lock(). */
void display_unlock(void);

#ifdef __cplusplus
}
#endif

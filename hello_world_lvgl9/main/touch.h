/**
 * @file touch.h
 * @brief GT911 touch bring-up using the vendored lvgl_touch driver, wired to
 *        an LVGL v9 pointer input device.
 */
#pragma once

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Reset + init the GT911 (via the vendor lvgl_touch/lvgl_esp32_drivers
 *        components) and register it as an LVGL v9 pointer indev bound to @p disp.
 *
 * Because the indev is bound to the display, LVGL rotates the raw (portrait)
 * touch coordinates to the display's landscape orientation automatically.
 *
 * @param disp  The LVGL display returned by display_init().
 * @return The created LVGL input device, or NULL on failure.
 */
lv_indev_t *touch_init(lv_display_t *disp);

#ifdef __cplusplus
}
#endif

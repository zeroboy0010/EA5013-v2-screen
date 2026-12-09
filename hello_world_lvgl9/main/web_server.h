/**
 * @file web_server.h
 * @brief Tiny HTTP server that serves an upload page and pushes uploaded
 *        JPEGs to the photo frame.
 */
#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Start the HTTP server (call after Wi-Fi has an IP).
 *        Serves:
 *          GET  /        -> upload web page
 *          POST /upload  -> raw JPEG body, shown on the display
 * @return ESP_OK on success.
 */
esp_err_t web_server_start(void);

#ifdef __cplusplus
}
#endif

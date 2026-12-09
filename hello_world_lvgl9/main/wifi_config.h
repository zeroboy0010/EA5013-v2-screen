/**
 * @file wifi_config.h
 * @brief Wi-Fi station credentials + connection helpers for the photo frame.
 *
 * Edit WIFI_SSID / WIFI_PASSWORD to match your network, then rebuild.
 */
#pragma once

#include <stdbool.h>
#include "esp_netif.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Change these to your network ---- */
#define WIFI_SSID           "BVC-R&D"
#define WIFI_PASSWORD       "BVC@2026M"

#define WIFI_MAXIMUM_RETRY  8
#define WIFI_CONNECTED_BIT  BIT0
#define WIFI_FAIL_BIT       BIT1

/**
 * @brief Bring up NVS + Wi-Fi in station mode and block until we either get an
 *        IP or exhaust the retries.
 * @return true if connected (IP acquired), false otherwise.
 */
bool wifi_init(void);

/** @brief Whether the station currently has an IP. */
bool wifi_is_connected(void);

/**
 * @brief Copy the current IPv4 address as a string (e.g. "192.168.1.42").
 * @param out   destination buffer
 * @param len   size of @p out (>= 16 recommended)
 * @return true if an address was written, false if not connected.
 */
bool wifi_get_ip(char *out, size_t len);

#ifdef __cplusplus
}
#endif

/**
 * @file main.c
 * @brief Wi-Fi photo frame on ESP32-S3 + LVGL v9 RGB LCD.
 *
 * Boots the display, joins Wi-Fi, then starts an HTTP server. Open the shown
 * URL in a browser on the same network and upload a JPEG to display it.
 */
#include "esp_log.h"
#include "lvgl.h"

#include "display.h"
#include "touch.h"
#include "wifi_config.h"
#include "photo_frame.h"
#include "web_server.h"
#include "storage.h"

static const char *TAG = "app";

void app_main(void)
{
    ESP_LOGI(TAG, "Starting LVGL v9 Wi-Fi photo frame");

    lv_display_t *disp = display_init();
    if (disp == NULL) {
        ESP_LOGE(TAG, "display init failed");
        return;
    }

    /* esp_lvgl_port runs LVGL in its own task -> hold the lock while we build
     * the UI and register touch. */
    if (display_lock(0)) {
        touch_init(disp);
        photo_frame_init(disp);
        display_unlock();
    }

    /* Mount flash storage and re-show the last photo (if any) immediately,
     * before Wi-Fi -- the frame keeps its picture across reboots. */
    char saved_path[32];
    if (storage_init() && storage_get_saved_photo(saved_path, sizeof(saved_path))) {
        photo_frame_show_file(saved_path);
    }

    /* Connect to Wi-Fi (blocks until connected or retries exhausted). */
    bool connected = wifi_init();
    if (!connected) {
        photo_frame_set_status("Wi-Fi failed\ncheck credentials in wifi_config.h");
        ESP_LOGE(TAG, "Wi-Fi not connected; server not started");
        return;
    }

    if (web_server_start() != ESP_OK) {
        photo_frame_set_status("HTTP server failed to start");
        return;
    }

    char ip[16];
    char msg[96];
    if (wifi_get_ip(ip, sizeof(ip))) {
        snprintf(msg, sizeof(msg), "Photo Frame ready\nopen  http://%s/", ip);
    } else {
        snprintf(msg, sizeof(msg), "Photo Frame ready");
    }
    photo_frame_set_status(msg);

    ESP_LOGI(TAG, "Ready. %s", msg);
}

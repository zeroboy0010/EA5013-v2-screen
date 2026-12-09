/**
 * @file storage.c
 * @brief SPIFFS-backed persistence for the uploaded photo.
 *
 * The photo is stored under a single fixed name whose extension records the
 * format, e.g. /spiffs/photo.png. LVGL loads it through its POSIX FS driver as
 * "S:/photo.png" (letter 'S' mapped to /spiffs in sdkconfig).
 */
#include "storage.h"

#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "esp_spiffs.h"

static const char *TAG = "storage";

#define PHOTO_BASENAME "photo"

/* Both possible on-flash paths, longest-lived first is irrelevant here. */
static const char *k_exts[] = { "jpg", "png" };

static void posix_path(char *out, size_t out_len, const char *ext)
{
    snprintf(out, out_len, STORAGE_MOUNT_POINT "/" PHOTO_BASENAME ".%s", ext);
}

bool storage_init(void)
{
    esp_vfs_spiffs_conf_t conf = {
        .base_path = STORAGE_MOUNT_POINT,
        .partition_label = "storage",
        .max_files = 4,
        .format_if_mount_failed = true,
    };

    esp_err_t ret = esp_vfs_spiffs_register(&conf);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "SPIFFS mount failed: %s", esp_err_to_name(ret));
        return false;
    }

    size_t total = 0, used = 0;
    if (esp_spiffs_info("storage", &total, &used) == ESP_OK) {
        ESP_LOGI(TAG, "SPIFFS mounted: %u/%u bytes used", (unsigned)used, (unsigned)total);
    }
    return true;
}

static void remove_all_photos(void)
{
    char p[64];
    for (size_t i = 0; i < sizeof(k_exts) / sizeof(k_exts[0]); i++) {
        posix_path(p, sizeof(p), k_exts[i]);
        remove(p);   /* ignore errors: file may not exist */
    }
}

bool storage_save_photo(const void *data, size_t len, const char *ext,
                        char *out_lv_path, size_t out_len)
{
    remove_all_photos();

    char p[64];
    posix_path(p, sizeof(p), ext);

    FILE *f = fopen(p, "wb");
    if (f == NULL) {
        ESP_LOGE(TAG, "fopen(%s) failed", p);
        return false;
    }
    size_t written = fwrite(data, 1, len, f);
    fclose(f);

    if (written != len) {
        ESP_LOGE(TAG, "short write: %u/%u (SPIFFS full?)", (unsigned)written, (unsigned)len);
        remove(p);
        return false;
    }

    snprintf(out_lv_path, out_len, "S:/" PHOTO_BASENAME ".%s", ext);
    ESP_LOGI(TAG, "saved %s (%u bytes) -> %s", p, (unsigned)len, out_lv_path);
    return true;
}

bool storage_get_saved_photo(char *out_lv_path, size_t out_len)
{
    char p[64];
    for (size_t i = 0; i < sizeof(k_exts) / sizeof(k_exts[0]); i++) {
        posix_path(p, sizeof(p), k_exts[i]);
        FILE *f = fopen(p, "rb");
        if (f != NULL) {
            fclose(f);
            snprintf(out_lv_path, out_len, "S:/" PHOTO_BASENAME ".%s", k_exts[i]);
            return true;
        }
    }
    return false;
}

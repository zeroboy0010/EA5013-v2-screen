/**
 * @file photo_frame.c
 * @brief Full-screen photo view backed by LVGL's TJpgDec / LodePNG decoders.
 *
 * The image is loaded from a file on flash (SPIFFS, via LVGL's POSIX FS driver),
 * so the decoder streams from the file and the photo persists across reboots.
 *
 * The panel is 16-bit (RGB565), so smooth gradients would band. To hide that we
 * render the decoded+scaled image to a full-colour snapshot and apply ordered
 * (Bayer) dithering while packing it down to RGB565, then display the dithered
 * result -- gradients look close to 24-bit.
 */
#include "photo_frame.h"
#include "display.h"

#include <string.h>
#include "esp_log.h"
#include "esp_heap_caps.h"

static const char *TAG = "photo";

static lv_obj_t *s_img;      /* full-screen image object    */
static lv_obj_t *s_status;   /* centered instruction label  */
static int32_t   s_scr_w;
static int32_t   s_scr_h;

/* The dithered RGB565 image we ultimately display (kept alive while shown). */
static uint16_t       *s_dither_buf;
static lv_image_dsc_t  s_dither_dsc;

/* 4x4 Bayer ordered-dither matrix, values 0..15. */
static const uint8_t k_bayer[4][4] = {
    {  0,  8,  2, 10 },
    { 12,  4, 14,  6 },
    {  3, 11,  1,  9 },
    { 15,  7, 13,  5 },
};

static inline uint8_t clamp8(int v)
{
    return v < 0 ? 0 : (v > 255 ? 255 : (uint8_t)v);
}

/**
 * Ordered-dither an ARGB8888 snapshot down to RGB565 into s_dither_buf and
 * point s_dither_dsc at it. Returns true on success.
 */
static bool dither_snapshot_to_rgb565(const lv_draw_buf_t *snap)
{
    const int32_t  w      = snap->header.w;
    const int32_t  h      = snap->header.h;
    const uint32_t stride = snap->header.stride;   /* bytes per source row */

    uint16_t *dst = heap_caps_malloc((size_t)w * h * 2, MALLOC_CAP_SPIRAM);
    if (dst == NULL) {
        ESP_LOGE(TAG, "no PSRAM for dithered image");
        return false;
    }

    for (int32_t y = 0; y < h; y++) {
        const lv_color32_t *src = (const lv_color32_t *)(snap->data + (size_t)y * stride);
        uint16_t *out = dst + (size_t)y * w;
        for (int32_t x = 0; x < w; x++) {
            int t = k_bayer[y & 3][x & 3];        /* 0..15 */
            /* R,B use 5 bits (quant step 8); G uses 6 bits (step 4). Spread the
             * dither noise across roughly one quantisation step, centred on 0. */
            int nrb = (t >> 1) - 4;               /* -4..+3 */
            int ng  = (t >> 2) - 2;               /* -2..+1 */
            uint8_t r = clamp8(src[x].red   + nrb);
            uint8_t g = clamp8(src[x].green + ng);
            uint8_t b = clamp8(src[x].blue  + nrb);
            /* Let LVGL pack RGB565 so the byte order matches the framebuffer. */
            out[x] = lv_color_to_u16(lv_color_make(r, g, b));
        }
    }

    if (s_dither_buf) {
        heap_caps_free(s_dither_buf);
    }
    s_dither_buf = dst;

    memset(&s_dither_dsc, 0, sizeof(s_dither_dsc));
    s_dither_dsc.header.magic  = LV_IMAGE_HEADER_MAGIC;
    s_dither_dsc.header.cf     = LV_COLOR_FORMAT_RGB565;
    s_dither_dsc.header.w      = w;
    s_dither_dsc.header.h      = h;
    s_dither_dsc.header.stride = w * 2;
    s_dither_dsc.data_size     = (uint32_t)w * h * 2;
    s_dither_dsc.data          = (const uint8_t *)s_dither_buf;
    return true;
}

void photo_frame_init(lv_display_t *disp)
{
    s_scr_w = lv_display_get_horizontal_resolution(disp);
    s_scr_h = lv_display_get_vertical_resolution(disp);

    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_black(), LV_PART_MAIN);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

    /* Full-screen image. LV_IMAGE_ALIGN_CONTAIN makes LVGL scale the source
     * down/up to the largest size that fits inside this area while keeping the
     * aspect ratio, and centers it -- no manual scaling/pivot math needed. */
    s_img = lv_image_create(scr);
    lv_obj_set_size(s_img, s_scr_w, s_scr_h);
    lv_obj_set_pos(s_img, 0, 0);
    lv_image_set_inner_align(s_img, LV_IMAGE_ALIGN_CONTAIN);
    lv_obj_add_flag(s_img, LV_OBJ_FLAG_HIDDEN);

    s_status = lv_label_create(scr);
    lv_label_set_long_mode(s_status, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(s_status, s_scr_w - 40);
    lv_obj_set_style_text_align(s_status, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_style_text_color(s_status, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_text_font(s_status, &lv_font_montserrat_28, LV_PART_MAIN);
    lv_label_set_text(s_status, "Photo Frame\nconnecting...");
    lv_obj_center(s_status);
}

void photo_frame_set_status(const char *text)
{
    if (text == NULL) {
        return;
    }
    if (display_lock(0)) {
        lv_label_set_text(s_status, text);
        display_unlock();
    }
}

bool photo_frame_show_file(const char *lv_path)
{
    if (lv_path == NULL) {
        return false;
    }

    if (!display_lock(0)) {
        return false;
    }

    /* Drop any previous source, then verify the file decodes before committing,
     * so a bad file returns a clean error instead of a blank/garbled screen. */
    lv_image_set_src(s_img, NULL);

    lv_image_header_t hdr;
    bool ok = (lv_image_decoder_get_info(lv_path, &hdr) == LV_RESULT_OK) &&
              hdr.w > 0 && hdr.h > 0;
    if (!ok) {
        ESP_LOGW(TAG, "decode/info failed for %s", lv_path);
        display_unlock();
        return false;
    }

    /* Point the (screen-sized, CONTAIN) image object at the file, then render it
     * to a full-colour snapshot. lv_snapshot_take() decodes + scales the image
     * off-screen on THIS task's stack -- hence the enlarged caller stacks. */
    lv_image_set_src(s_img, lv_path);
    lv_obj_clear_flag(s_img, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_status, LV_OBJ_FLAG_HIDDEN);

    lv_draw_buf_t *snap = lv_snapshot_take(s_img, LV_COLOR_FORMAT_ARGB8888);
    if (snap != NULL) {
        if (dither_snapshot_to_rgb565(snap)) {
            /* Swap the file source for the dithered RGB565 image. Done under the
             * same lock, so the undithered frame is never drawn to the panel. */
            lv_image_set_src(s_img, &s_dither_dsc);
        }
        lv_draw_buf_destroy(snap);
    } else {
        ESP_LOGW(TAG, "snapshot failed; showing undithered");
    }

    display_unlock();
    ESP_LOGI(TAG, "showing %s %dx%d; heap free: internal=%u PSRAM=%u",
             lv_path, (int)hdr.w, (int)hdr.h,
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    return true;
}

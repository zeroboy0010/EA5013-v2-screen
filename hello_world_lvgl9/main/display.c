/**
 * @file display.c
 * @brief RGB LCD panel bring-up + LVGL v9 registration via esp_lvgl_port.
 */
#include "display.h"
#include "display_pins.h"

#include "esp_log.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "driver/gpio.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_rgb.h"
#include "esp_lvgl_port.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "display";

/* ---------------------------------------------------------------------------
 * VSYNC-synchronised flush, ported from the factory driver
 * (EA5013-v2-screen official_from_factory, components/lvgl/porting/
 * lv_port_disp.c, CONFIG_EXAMPLE_AVOID_TEAR_EFFECT_WITH_SEM).
 *
 * The panel scans a single PSRAM frame buffer continuously. Copying new pixels
 * into it at a random moment shows a half-old/half-new frame (tearing, a brief
 * flash). Instead, each flush signals "GUI ready", waits until the panel's next
 * VSYNC, and only then copies the area into the frame buffer.
 * ------------------------------------------------------------------------- */
#if CONFIG_EXAMPLE_AVOID_TEAR_EFFECT_WITH_SEM && !CONFIG_EXAMPLE_DOUBLE_FB
static esp_lcd_panel_handle_t s_panel;
static SemaphoreHandle_t      s_sem_vsync_end;
static SemaphoreHandle_t      s_sem_gui_ready;

static bool IRAM_ATTR on_vsync(esp_lcd_panel_handle_t panel,
                               const esp_lcd_rgb_panel_event_data_t *edata,
                               void *user_ctx)
{
    BaseType_t woken = pdFALSE;
    if (xSemaphoreTakeFromISR(s_sem_gui_ready, &woken) == pdTRUE) {
        xSemaphoreGiveFromISR(s_sem_vsync_end, &woken);
    }
    return woken == pdTRUE;
}

static void flush_vsync(lv_display_t *disp, const lv_area_t *area, uint8_t *px)
{
    xSemaphoreGive(s_sem_gui_ready);
    /* One frame is ~40-60 ms at 8-12 MHz; the timeout only guards against a
     * stalled panel, as in the factory code. */
    if (xSemaphoreTake(s_sem_vsync_end, pdMS_TO_TICKS(200)) != pdTRUE) {
        ESP_LOGW(TAG, "VSYNC wait timed out");
    }
    esp_lcd_panel_draw_bitmap(s_panel, area->x1, area->y1,
                              area->x2 + 1, area->y2 + 1, px);
    lv_display_flush_ready(disp);
}
#endif /* CONFIG_EXAMPLE_AVOID_TEAR_EFFECT_WITH_SEM && !CONFIG_EXAMPLE_DOUBLE_FB */

/* ---------------------------------------------------------------------------
 * LVGL custom allocator -> PSRAM.
 *
 * The project selects CONFIG_LV_USE_CUSTOM_MALLOC, so LVGL calls these hooks
 * for every allocation. Routing them to the 8 MB PSRAM lets image decoders
 * (LodePNG/TJpgDec), snapshots and layers use megabytes without touching the
 * ~200 KB of internal RAM (kept free for stacks/Wi-Fi/DMA). Display draw
 * buffers are allocated separately by esp_lvgl_port with their own caps.
 *
 * These live in display.c (already in the build) rather than a new file, so a
 * plain `ninja` relink picks them up without a CMake reconfigure.
 * ------------------------------------------------------------------------- */
void  lv_mem_init(void)   { /* PSRAM heap already registered at startup */ }
void  lv_mem_deinit(void) { }

lv_mem_pool_t lv_mem_add_pool(void *mem, size_t bytes)
{
    LV_UNUSED(mem);
    LV_UNUSED(bytes);
    return NULL;   /* pools unsupported: we use the ESP-IDF PSRAM heap directly */
}
void lv_mem_remove_pool(lv_mem_pool_t pool) { LV_UNUSED(pool); }

void *lv_malloc_core(size_t size)
{
    return heap_caps_malloc(size, MALLOC_CAP_SPIRAM);
}
void *lv_realloc_core(void *p, size_t new_size)
{
    return heap_caps_realloc(p, new_size, MALLOC_CAP_SPIRAM);
}
void lv_free_core(void *p) { heap_caps_free(p); }

void lv_mem_monitor_core(lv_mem_monitor_t *mon_p) { LV_UNUSED(mon_p); }
lv_result_t lv_mem_test_core(void) { return LV_RESULT_OK; }

/* Turn on the LCD backlight GPIO. */
static void backlight_init(void)
{
    gpio_config_t bk_cfg = {
        .mode = GPIO_MODE_OUTPUT,
        .pin_bit_mask = 1ULL << GPIO_LCD_BL,
    };
    ESP_ERROR_CHECK(gpio_config(&bk_cfg));
    gpio_set_level(GPIO_LCD_BL, LCD_BL_ON_LEVEL);
}

static esp_lcd_panel_handle_t rgb_panel_init(void)
{
    ESP_LOGI(TAG, "Install RGB LCD panel driver (%dx%d)", LCD_H_RES, LCD_V_RES);

    esp_lcd_rgb_panel_config_t panel_config = {
        .clk_src = LCD_CLK_SRC_DEFAULT,
        .data_width = 16,                 /* RGB565 -> 16 data lines */
        .psram_trans_align = 64,
#if CONFIG_EXAMPLE_DOUBLE_FB
        .num_fbs = 2,                     /* two PSRAM frame buffers, swapped at VSYNC */
#else
        .num_fbs = 1,                     /* single PSRAM frame buffer (factory default) */
#endif
#if CONFIG_EXAMPLE_USE_BOUNCE_BUFFER
        .bounce_buffer_size_px = LCD_BOUNCE_BUFFER_LINES * LCD_H_RES,
#endif
        .disp_gpio_num = GPIO_NUM_NC,
        .pclk_gpio_num = GPIO_LCD_PCLK,
        .vsync_gpio_num = GPIO_LCD_VSYNC,
        .hsync_gpio_num = GPIO_LCD_HSYNC,
        .de_gpio_num = GPIO_LCD_DE,
        .data_gpio_nums = {
            GPIO_LCD_B0, GPIO_LCD_B1, GPIO_LCD_B2, GPIO_LCD_B3, GPIO_LCD_B4,
            GPIO_LCD_G0, GPIO_LCD_G1, GPIO_LCD_G2, GPIO_LCD_G3, GPIO_LCD_G4, GPIO_LCD_G5,
            GPIO_LCD_R0, GPIO_LCD_R1, GPIO_LCD_R2, GPIO_LCD_R3, GPIO_LCD_R4,
        },
        .timings = {
            .pclk_hz = LCD_PIXEL_CLOCK_HZ,
            .h_res = LCD_H_RES,
            .v_res = LCD_V_RES,
            .hsync_back_porch = LCD_HSYNC_BACK_PORCH,
            .hsync_front_porch = LCD_HSYNC_FRONT_PORCH,
            .hsync_pulse_width = LCD_HSYNC_PULSE_WIDTH,
            .vsync_back_porch = LCD_VSYNC_BACK_PORCH,
            .vsync_front_porch = LCD_VSYNC_FRONT_PORCH,
            .vsync_pulse_width = LCD_VSYNC_PULSE_WIDTH,
            .flags.pclk_active_neg = LCD_PCLK_ACTIVE_NEG,
        },
        .flags.fb_in_psram = true,        /* frame buffers live in PSRAM */
    };

    esp_lcd_panel_handle_t panel = NULL;
    ESP_ERROR_CHECK(esp_lcd_new_rgb_panel(&panel_config, &panel));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(panel));
    ESP_ERROR_CHECK(esp_lcd_panel_init(panel));
    return panel;
}

lv_display_t *display_init(void)
{
    backlight_init();
    esp_lcd_panel_handle_t panel = rgb_panel_init();

    /* Start the LVGL v9 port task (owns lv_init, tick, timer handler).
     *
     * Image decoding happens inside this task while rendering: LodePNG expands
     * a whole PNG and TJpgDec keeps a 4 KB work buffer on the stack. The port's
     * 7 KB default overflows on the first photo, so give it real room. */
    lvgl_port_cfg_t port_cfg = ESP_LVGL_PORT_INIT_CONFIG();
    port_cfg.task_stack = 32 * 1024;
    /* The RGB panel ISR and Wi-Fi both live on core 0. Keep LVGL's heavy
     * rendering/decoding on core 1 so it can't delay them. */
    port_cfg.task_affinity = 1;
    ESP_ERROR_CHECK(lvgl_port_init(&port_cfg));

    /* Register the RGB panel as an LVGL display in its NATIVE PORTRAIT
     * orientation (480 x 854).
     *
     * NOTE: LVGL software rotation (sw_rotate + LV_DISPLAY_ROTATION_90) was
     * tried for a landscape UI, but on this board it deterministically fed the
     * RGB driver a bogus copy length and crashed on the first flush. The plain
     * non-rotated partial-buffer path below is the well-tested configuration,
     * so we use it and keep the UI portrait. */
    const lvgl_port_display_cfg_t disp_cfg = {
        .panel_handle = panel,
#if CONFIG_EXAMPLE_DOUBLE_FB
        /* LVGL renders straight into the panel's two frame buffers. */
        .buffer_size = LCD_H_RES * LCD_V_RES,
#else
        .buffer_size = LCD_H_RES * LCD_DRAW_BUF_LINES, /* see display_pins.h */
#endif
        .double_buffer = true,
        .hres = LCD_H_RES,                /* native portrait resolution */
        .vres = LCD_V_RES,
        .monochrome = false,
        .flags = {
            .buff_spiram = true,
            .sw_rotate = false,
#if CONFIG_EXAMPLE_DOUBLE_FB
            .full_refresh = true,         /* keeps both frame buffers in sync */
#endif
        },
    };
    const lvgl_port_display_rgb_cfg_t rgb_cfg = {
        .flags = {
            .bb_mode = CONFIG_EXAMPLE_USE_BOUNCE_BUFFER,
            .avoid_tearing = CONFIG_EXAMPLE_DOUBLE_FB,
        },
    };

    lv_display_t *disp = lvgl_port_add_disp_rgb(&disp_cfg, &rgb_cfg);
    if (disp == NULL) {
        ESP_LOGE(TAG, "lvgl_port_add_disp_rgb failed");
        return NULL;
    }

    ESP_LOGI(TAG, "options: AVOID_TEAR_WITH_SEM=%d DOUBLE_FB=%d BOUNCE_BUFFER=%d "
             "draw_buf_lines=%d pclk=%d Hz",
             CONFIG_EXAMPLE_AVOID_TEAR_EFFECT_WITH_SEM, CONFIG_EXAMPLE_DOUBLE_FB,
             CONFIG_EXAMPLE_USE_BOUNCE_BUFFER,
             CONFIG_EXAMPLE_DOUBLE_FB ? LCD_V_RES : LCD_DRAW_BUF_LINES,
             LCD_PIXEL_CLOCK_HZ);

#if CONFIG_EXAMPLE_AVOID_TEAR_EFFECT_WITH_SEM && !CONFIG_EXAMPLE_DOUBLE_FB
    /* Replace the port's immediate flush with the factory VSYNC-synced one.
     * Registering our on_vsync replaces the port's VSYNC callback, which it
     * only needs for full_refresh/direct mode (DOUBLE_FB, not used here). */
    s_panel = panel;
    s_sem_vsync_end = xSemaphoreCreateBinary();
    s_sem_gui_ready = xSemaphoreCreateBinary();
    assert(s_sem_vsync_end && s_sem_gui_ready);
    const esp_lcd_rgb_panel_event_callbacks_t cbs = { .on_vsync = on_vsync };
    ESP_ERROR_CHECK(esp_lcd_rgb_panel_register_event_callbacks(panel, &cbs, NULL));
    lvgl_port_lock(0);
    lv_display_set_flush_cb(disp, flush_vsync);
    lvgl_port_unlock();
#endif

    ESP_LOGI(TAG, "LVGL v9 display registered (portrait %dx%d)",
             (int)lv_display_get_horizontal_resolution(disp),
             (int)lv_display_get_vertical_resolution(disp));
    return disp;
}

bool display_lock(uint32_t timeout_ms)
{
    return lvgl_port_lock(timeout_ms);
}

void display_unlock(void)
{
    lvgl_port_unlock();
}

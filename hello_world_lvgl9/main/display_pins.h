/**
 * @file display_pins.h
 * @brief RGB LCD pin map + timings for the EYA ESP32-S3 display board.
 *
 * NOTE: named display_pins.h (not bsp_board.h) to avoid colliding with the
 * vendor touch component's own components/lvgl_esp32_drivers/include/bsp_board.h.
 *
 * Values mirror the original (LVGL v8) project's `bsp_board.h`, for the
 * currently active panel:  LCD_5r0_480x854  (EP5008S, 480 x 854 RGB565).
 */
#pragma once

#include "driver/gpio.h"

/* ---------------- Panel resolution ---------------- */
#define LCD_H_RES           (480)
#define LCD_V_RES           (854)
#define LCD_BIT_PER_PIXEL   (16)      /* RGB565, 16-bit parallel */

/* ---------------- RGB timing (EP5008S, 480x854) ---------------- */
/* Refresh rate = pclk / (528 x 897 total px per frame).
 *   8 MHz -> ~17 Hz (visible flicker), 10 MHz -> ~21 Hz,
 *  12 MHz -> ~25 Hz (factory value), 16 MHz -> ~34 Hz (trembled).
 * Like EA5013-v2-screen v9 there are no bounce buffers: the DMA reads the
 * PSRAM frame buffer directly. */
#define LCD_PIXEL_CLOCK_HZ  (12 * 1000 * 1000)  /* EA5013-v2-screen v9 value (main.c: pclk = 10 MHz) */
#define LCD_HSYNC_BACK_PORCH   (30)
#define LCD_HSYNC_FRONT_PORCH  (12)
#define LCD_HSYNC_PULSE_WIDTH  (6)
#define LCD_VSYNC_BACK_PORCH   (30)
#define LCD_VSYNC_FRONT_PORCH  (12)
#define LCD_VSYNC_PULSE_WIDTH  (1)
/* Pixel clock edge. EA5013-v2-screen v9 and the factory driver both use
 * false for this panel. Earlier, with other settings, false gave a trembling
 * "shadow"; if that comes back at 10 MHz, flip this to true. */
#define LCD_PCLK_ACTIVE_NEG    (false)

/* ---------------- Display driver options (as the factory lv_port_disp.c) ----
 * Set each to 1 or 0 and rebuild. Same names as EA5013-v2-screen
 * official_from_factory, so settings can be compared 1:1.
 */

/* 1: each flush waits for the panel's next VSYNC before copying pixels into the
 *    frame buffer (factory default). Avoids half-old/half-new frames.
 * 0: copy immediately (esp_lvgl_port default).
 * Ignored when CONFIG_EXAMPLE_DOUBLE_FB = 1 (that mode syncs on its own). */
#ifndef CONFIG_EXAMPLE_AVOID_TEAR_EFFECT_WITH_SEM
#define CONFIG_EXAMPLE_AVOID_TEAR_EFFECT_WITH_SEM 1
#endif

/* 1: two frame buffers in PSRAM; LVGL draws the WHOLE screen into the hidden
 *    one and the panel switches to it at VSYNC (full refresh, no tearing).
 *    Uses ~1.6 MB PSRAM and ignores LCD_DRAW_BUF_LINES.
 * 0: one frame buffer + separate LVGL draw buffers (factory default). */
#ifndef CONFIG_EXAMPLE_DOUBLE_FB
#define CONFIG_EXAMPLE_DOUBLE_FB 1
#endif

/* 1: the DMA streams the screen from small internal-RAM "bounce" buffers that
 *    an ISR refills from the PSRAM frame buffer. Steadier picture when the CPU
 *    or Wi-Fi also use PSRAM, costs ~13 KB internal RAM.
 *    Best with CONFIG_LCD_RGB_ISR_IRAM_SAFE=y in sdkconfig.
 * 0: the DMA reads the PSRAM frame buffer directly (factory default). */
#ifndef CONFIG_EXAMPLE_USE_BOUNCE_BUFFER
#define CONFIG_EXAMPLE_USE_BOUNCE_BUFFER 1
#endif
/* Bounce buffer height. Must divide 854 (= 2 x 7 x 61) and give an EVEN number
 * of chunks per frame: 7 lines -> 122 chunks. */
#define LCD_BOUNCE_BUFFER_LINES   (7)

/* LVGL draw buffer height in lines (x2 buffers, in PSRAM), when DOUBLE_FB = 0.
 * 854 = full screen. The factory driver used 700. Smaller = less PSRAM
 * traffic; with AVOID_TEAR each chunk waits one VSYNC, so redraws take longer. */
#define LCD_DRAW_BUF_LINES        (LCD_V_RES)

/* ---------------- Control / sync pins ---------------- */
#define GPIO_LCD_BL     (GPIO_NUM_1)
#define GPIO_LCD_DE     (GPIO_NUM_5)
#define GPIO_LCD_VSYNC  (GPIO_NUM_2)
#define GPIO_LCD_HSYNC  (GPIO_NUM_4)
#define GPIO_LCD_PCLK   (GPIO_NUM_6)

/* ---------------- Data pins (16-bit RGB565) ---------------- */
#define GPIO_LCD_B0     (GPIO_NUM_7)
#define GPIO_LCD_B1     (GPIO_NUM_15)
#define GPIO_LCD_B2     (GPIO_NUM_16)
#define GPIO_LCD_B3     (GPIO_NUM_8)
#define GPIO_LCD_B4     (GPIO_NUM_3)

#define GPIO_LCD_G0     (GPIO_NUM_46)
#define GPIO_LCD_G1     (GPIO_NUM_9)
#define GPIO_LCD_G2     (GPIO_NUM_10)
#define GPIO_LCD_G3     (GPIO_NUM_11)
#define GPIO_LCD_G4     (GPIO_NUM_12)
#define GPIO_LCD_G5     (GPIO_NUM_13)

#define GPIO_LCD_R0     (GPIO_NUM_14)
#define GPIO_LCD_R1     (GPIO_NUM_21)
#define GPIO_LCD_R2     (GPIO_NUM_47)
#define GPIO_LCD_R3     (GPIO_NUM_48)
#define GPIO_LCD_R4     (GPIO_NUM_45)

/* ---------------- Backlight active level ---------------- */
#define LCD_BL_ON_LEVEL     (1)

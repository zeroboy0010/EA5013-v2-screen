# Hello World — ESP32-S3 + LVGL v9 (landscape + touch test)

An ESP-IDF project that brings up the RGB LCD on the EYA ESP32-S3 display
board with **LVGL v9**, rotated to **landscape (854 × 480)**, showing:

- a **"Hello World"** title,
- a **tap-counter button** (proves touch *clicks* work),
- a **live red cursor dot + X/Y readout** that follows your finger (GT911),
- LVGL's built-in **FPS + CPU overlay** in the bottom-right corner.

Unlike the parent project (which bundles LVGL v8 under `components/`), this
project pulls LVGL v9 and Espressif's `esp_lvgl_port` through the IDF
**component manager** (see [main/idf_component.yml](main/idf_component.yml)),
so there are no vendored graphics sources to maintain.

## Hardware (matches the parent board)

| Item        | Value                                             |
|-------------|---------------------------------------------------|
| MCU         | ESP32-S3 (Xtensa)                                 |
| Flash       | 16 MB                                             |
| PSRAM       | Octal, 80 MHz (holds the RGB frame buffers)       |
| Panel       | 480 × 854 RGB565 parallel (EP5008S)               |
| Backlight   | GPIO1                                             |
| RGB sync    | DE=5, VSYNC=2, HSYNC=4, PCLK=6                    |
| Data pins   | B0-4=7,15,16,8,3 · G0-5=46,9,10,11,12,13 · R0-4=14,21,47,48,45 |

Touch: **GT911** on I²C (SCL=41, SDA=42), RST=GPIO40, INT=GPIO39, addr `0x5D`.

Display pins/timings live in [main/display_pins.h](main/display_pins.h). Touch
uses the **vendored driver copied from the parent project** — see below.

## Touch driver: vendored, not managed

Touch is handled by the same register-level driver the parent (LVGL v8)
project uses, copied into `components/`:

- `components/lvgl_esp32_drivers/` — `bsp_i2c` + `i2c_bus` (legacy I²C driver),
  I²C pins from its own `bsp_board.h` (SCL=41, SDA=42).
- `components/lvgl_touch/` — `gt911` (plus `CST3240`, `FT62XX`) register-level
  drivers.

[main/touch.c](main/touch.c) does the GT911 power-on reset + address select,
calls `gt911_init()` / `gt911_read_pos()`, and wires the result into an
**LVGL v9 pointer indev** (`lv_indev_create`). Because the indev is bound to
the display, LVGL rotates the raw portrait touch points into landscape
automatically. No managed `esp_lcd_touch_*` component is used.

> The vendor `bsp_board.h` is named the same as this project's old display
> header, so the display header was renamed to `display_pins.h` to avoid a
> collision.

If your unit uses a different panel, adjust the resolution + porch timings in
`display_pins.h`.

## Landscape rotation — why software rotation

RGB parallel panels can't rotate 90° in hardware (`esp_lcd_panel_swap_xy` is
unsupported), so this project uses LVGL **software rotation**
(`LV_DISPLAY_ROTATION_90`). That is incompatible with the direct-mode,
double-framebuffer *tearing-avoidance* path, so [main/display.c](main/display.c)
uses partial PSRAM draw buffers with `sw_rotate` instead. Trade-off: a little
more CPU per frame and no VSYNC tear-sync. If you ever want tear-free output,
keep the panel in native **portrait** (`480×854`), drop the rotation, and set
`avoid_tearing = true`.

`esp_lvgl_port` remaps the GT911 touch coordinates to the rotated display
automatically because the touch device is bound to the display in
`lvgl_port_add_touch()`.

## Build & flash

```sh
cd hello_world_lvgl9
idf.py set-target esp32s3   # first time only
idf.py build
idf.py -p <PORT> flash monitor
```

The first `build` downloads `lvgl/lvgl ^9.2` and
`espressif/esp_lvgl_port ^2.3` into `managed_components/`.

## Files

- `main/main.c` — landscape UI: title, tap-counter button, live touch readout.
- `main/display.c/.h` — RGB panel bring-up + LVGL v9 registration + rotation.
- `main/display_pins.h` — RGB LCD pin map and panel timings.
- `main/touch.c/.h` — GT911 reset/init (vendor driver) + LVGL v9 indev.
- `components/lvgl_touch/`, `components/lvgl_esp32_drivers/` — vendored touch stack.
- `sdkconfig.defaults` — target, 16 MB flash, octal PSRAM, LVGL fonts, perf monitor.

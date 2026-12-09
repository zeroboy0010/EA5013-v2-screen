/**
 * @file touch.c
 * @brief GT911 touch using the vendored lvgl_touch driver + LVGL v9 indev.
 *
 * This replaces the managed esp_lcd_touch_gt911 component with the same
 * touch stack the parent (LVGL v8) project uses:
 *   - components/lvgl_esp32_drivers : bsp_i2c + i2c_bus (legacy I2C driver)
 *   - components/lvgl_touch         : gt911 register-level driver
 *
 * The LVGL binding here is rewritten for the v9 indev API.
 */
#include "touch.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_log.h"

#include "bsp_i2c.h"   /* from lvgl_esp32_drivers component */
#include "gt911.h"     /* from lvgl_touch component          */

static const char *TAG = "touch";

/* GT911 reset / address-select lines on this board (see parent main.c
 * Touch_IO_RST): INT=GPIO39, RST=GPIO40. Ending with INT low selects the
 * 0x5D I2C address, which gt911_init() probes first. */
#define TOUCH_GPIO_INT  GPIO_NUM_39
#define TOUCH_GPIO_RST  GPIO_NUM_40

/* Reproduce the parent project's GT911 power-on reset + address selection. */
static void gt911_hw_reset(void)
{
    gpio_reset_pin(TOUCH_GPIO_INT);
    gpio_reset_pin(TOUCH_GPIO_RST);
    gpio_set_direction(TOUCH_GPIO_INT, GPIO_MODE_OUTPUT);
    gpio_set_direction(TOUCH_GPIO_RST, GPIO_MODE_OUTPUT);

    /* Both high, settle. */
    gpio_set_level(TOUCH_GPIO_RST, 1);
    gpio_set_level(TOUCH_GPIO_INT, 1);
    vTaskDelay(pdMS_TO_TICKS(50));

    /* Assert reset (both low). */
    gpio_set_level(TOUCH_GPIO_INT, 0);
    gpio_set_level(TOUCH_GPIO_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(20));

    /* Release reset while INT is low -> I2C address 0x5D. */
    gpio_set_level(TOUCH_GPIO_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(TOUCH_GPIO_INT, 0);
    vTaskDelay(pdMS_TO_TICKS(50));
}

/* LVGL v9 read callback. Provide RAW (native portrait) coordinates; LVGL
 * rotates them to the landscape display because this indev is bound to it. */
static void touchpad_read_cb(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void)indev;
    static uint16_t last_x = 0;
    static uint16_t last_y = 0;
    uint8_t points = 0;
    uint16_t x = 0, y = 0;

    gt911_read_pos(&points, &x, &y);

    if (points > 0) {
        last_x = x;
        last_y = y;
        data->point.x = last_x;
        data->point.y = last_y;
        data->state = LV_INDEV_STATE_PRESSED;
    } else {
        data->point.x = last_x;
        data->point.y = last_y;
        data->state = LV_INDEV_STATE_RELEASED;
    }
}

lv_indev_t *touch_init(lv_display_t *disp)
{
    /* 1. Legacy I2C bus (shared by the vendor gt911 driver). Mirrors the
     *    parent project's bsp_i2c_init(I2C_NUM_0, ...). Pins come from the
     *    vendor bsp_board.h (SCL=41, SDA=42). */
    if (bsp_i2c_init(I2C_NUM_0, 400000) != ESP_OK) {
        ESP_LOGE(TAG, "bsp_i2c_init failed");
        return NULL;
    }

    /* 2. Hardware reset + GT911 probe/init. */
    gt911_hw_reset();
    if (gt911_init() != ESP_OK) {
        ESP_LOGE(TAG, "gt911_init failed");
        return NULL;
    }

    /* 3. Register an LVGL v9 pointer indev bound to the display. */
    lv_indev_t *indev = lv_indev_create();
    lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(indev, touchpad_read_cb);
    lv_indev_set_display(indev, disp);

    ESP_LOGI(TAG, "GT911 touch registered (vendor driver)");
    return indev;
}

idf_component_register(
    SRCS
        "main.c"
        "display.c"
        "touch.c"
        "wifi_manager.c"
        "photo_frame.c"
        "web_server.c"
        "storage.c"
        "lvgl_mem_psram.c"   # LVGL custom allocator -> PSRAM
    INCLUDE_DIRS "."
    REQUIRES
        esp_lcd
        esp_timer
        driver
        esp_wifi             # station-mode Wi-Fi
        esp_netif
        esp_event
        nvs_flash
        esp_http_server      # upload web server
        spiffs               # flash storage for the saved photo
        lvgl_touch           # vendored GT911 register-level driver
        lvgl_esp32_drivers   # vendored bsp_i2c + i2c_bus (legacy I2C)
)

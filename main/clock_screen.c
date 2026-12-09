#include "clock_screen.h"
#include "clock_config.h"
#include "khqr_img.h"
#include "lvgl.h"
#include <time.h>
#include <sys/time.h>
#include <stdio.h>
#include <string.h>

// Screen objects
static lv_obj_t *clock_screen = NULL;
static lv_obj_t *time_label = NULL;
static lv_obj_t *date_label = NULL;
static lv_obj_t *wifi_label = NULL;
static lv_obj_t *gold_price_label = NULL;
static lv_obj_t *payment_summary_label = NULL;
static lv_obj_t *payment_raw_label = NULL;
static lv_obj_t *picture_img = NULL;
static const lv_img_dsc_t *current_picture = &khqr_img;
static char current_payment_summary[256] = "Waiting for payment message...";
static char current_payment_raw[512] = "-";

static void picture_fit_to_area(lv_obj_t *img_obj, lv_coord_t max_w, lv_coord_t max_h)
{
    if (img_obj == NULL) {
        return;
    }

    lv_coord_t img_w = lv_obj_get_width(img_obj);
    lv_coord_t img_h = lv_obj_get_height(img_obj);
    if (img_w <= 0 || img_h <= 0 || max_w <= 0 || max_h <= 0) {
        lv_img_set_zoom(img_obj, LV_IMG_ZOOM_NONE);
        return;
    }

    uint32_t zoom_x = ((uint32_t)max_w * LV_IMG_ZOOM_NONE) / (uint32_t)img_w;
    uint32_t zoom_y = ((uint32_t)max_h * LV_IMG_ZOOM_NONE) / (uint32_t)img_h;
    uint32_t zoom = zoom_x < zoom_y ? zoom_x : zoom_y;

    if (zoom > LV_IMG_ZOOM_NONE) {
        zoom = LV_IMG_ZOOM_NONE;
    }
    if (zoom < 32) {
        zoom = 32;
    }

    lv_img_set_zoom(img_obj, (uint16_t)zoom);
}

// External variables
extern bool wifi_connected;

// Helper function to get current time string
static void get_time_string(char *buf, size_t buf_size)
{
    time_t now;
    struct tm timeinfo;
    time(&now);
    localtime_r(&now, &timeinfo);
    strftime(buf, buf_size, "%H:%M:%S", &timeinfo);
}

// Helper function to get current date string
static void get_date_string(char *buf, size_t buf_size)
{
    time_t now;
    struct tm timeinfo;
    time(&now);
    localtime_r(&now, &timeinfo);
    strftime(buf, buf_size, "%a %d %b %Y", &timeinfo);
}

void clock_screen_create(void)
{
    // Create main screen
    clock_screen = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(clock_screen, lv_color_hex(CLOCK_BG_COLOR), 0);
    lv_obj_set_style_border_width(clock_screen, 0, 0);
    
    // Create time label
    time_label = lv_label_create(clock_screen);
    lv_obj_set_style_text_color(time_label, lv_color_hex(TIME_TEXT_COLOR), 0);
    lv_obj_set_style_text_font(time_label, &lv_font_montserrat_32, 0);
    lv_label_set_text(time_label, "00:00:00");
    lv_obj_align(time_label, LV_ALIGN_TOP_MID, 0, 8);
    
    // Create date label
    date_label = lv_label_create(clock_screen);
    lv_obj_set_style_text_color(date_label, lv_color_hex(DATE_TEXT_COLOR), 0);
    lv_obj_set_style_text_font(date_label, &lv_font_montserrat_16, 0);
    lv_label_set_text(date_label, "--- -- --- ----");
    lv_obj_align_to(date_label, time_label, LV_ALIGN_OUT_BOTTOM_MID, 0, 2);
    
    // Create WiFi status label
    wifi_label = lv_label_create(clock_screen);
    lv_obj_set_style_text_font(wifi_label, &lv_font_montserrat_14, 0);
    lv_label_set_text(wifi_label, "WiFi: Disconnected");
    lv_obj_align_to(wifi_label, date_label, LV_ALIGN_OUT_BOTTOM_MID, 0, 4);

    // Picture block in center for portrait mode
    picture_img = lv_img_create(clock_screen);
    lv_img_set_src(picture_img, current_picture);
    picture_fit_to_area(picture_img, LV_HOR_RES - 36, LV_VER_RES / 2 - 20);
    lv_obj_align(picture_img, LV_ALIGN_CENTER, 0, -10);

    lv_obj_t *scan_hint = lv_label_create(clock_screen);
    lv_obj_set_style_text_color(scan_hint, lv_color_hex(DATE_TEXT_COLOR), 0);
    lv_obj_set_style_text_font(scan_hint, &lv_font_montserrat_14, 0);
    lv_label_set_text(scan_hint, "Payment picture");
    lv_obj_align_to(scan_hint, picture_img, LV_ALIGN_OUT_BOTTOM_MID, 0, 8);

    // Payment summary labels below picture
    payment_summary_label = lv_label_create(clock_screen);
    lv_obj_set_style_text_color(payment_summary_label, lv_color_hex(WIFI_CONNECTED_COLOR), 0);
    lv_obj_set_style_text_font(payment_summary_label, &lv_font_montserrat_16, 0);
    lv_label_set_long_mode(payment_summary_label, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(payment_summary_label, LV_HOR_RES - 20);
    lv_obj_set_style_text_align(payment_summary_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(payment_summary_label, current_payment_summary);
    lv_obj_align_to(payment_summary_label, scan_hint, LV_ALIGN_OUT_BOTTOM_MID, 0, 8);

    payment_raw_label = lv_label_create(clock_screen);
    lv_obj_set_style_text_color(payment_raw_label, lv_color_hex(DATE_TEXT_COLOR), 0);
    lv_obj_set_style_text_font(payment_raw_label, &lv_font_montserrat_14, 0);
    lv_label_set_long_mode(payment_raw_label, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(payment_raw_label, LV_HOR_RES - 20);
    lv_obj_set_style_text_align(payment_raw_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(payment_raw_label, current_payment_raw);
    lv_obj_align_to(payment_raw_label, payment_summary_label, LV_ALIGN_OUT_BOTTOM_MID, 0, 6);

    // Gold label intentionally disabled per UI requirement.
    gold_price_label = NULL;
}

void clock_screen_update(void)
{
    if (clock_screen == NULL) return;
    
    char time_str[32];
    char date_str[64];
    char wifi_str[32];
    
    // Update time
    get_time_string(time_str, sizeof(time_str));
    lv_label_set_text(time_label, time_str);
    
    // Update date
    get_date_string(date_str, sizeof(date_str));
    lv_label_set_text(date_label, date_str);
    
    // Update WiFi status
    if (wifi_connected) {
        snprintf(wifi_str, sizeof(wifi_str), "WiFi: Connected");
        lv_obj_set_style_text_color(wifi_label, lv_color_hex(WIFI_CONNECTED_COLOR), 0);
    } else {
        snprintf(wifi_str, sizeof(wifi_str), "WiFi: Disconnected");
        lv_obj_set_style_text_color(wifi_label, lv_color_hex(WIFI_DISCONNECTED_COLOR), 0);
    }
    lv_label_set_text(wifi_label, wifi_str);
}

void clock_screen_load(void)
{
    if (clock_screen == NULL) {
        clock_screen_create();
    }
    lv_scr_load(clock_screen);
    clock_screen_update();
}

void clock_screen_delete(void)
{
    if (clock_screen != NULL) {
        lv_obj_del(clock_screen);
        clock_screen = NULL;
        time_label = NULL;
        date_label = NULL;
        wifi_label = NULL;
        gold_price_label = NULL;
        payment_summary_label = NULL;
        payment_raw_label = NULL;
        picture_img = NULL;
    }
}

void clock_screen_update_gold_price(float price, float change, float change_percent)
{
    if (gold_price_label == NULL) return;
    
    char price_str[128];
    char title_line[64] = "XAU/USD - Gold Spot\n\n";
    char price_line[64];
    
    // Format price with comma separator
    int price_int = (int)price;
    int price_dec = (int)((price - price_int) * 100);
    
    snprintf(price_line, sizeof(price_line),
        "%d,%03d.%02d %+.2f(%+.2f%%)",
        price_int / 1000, price_int % 1000, price_dec,
        change, change_percent);
    
    snprintf(price_str, sizeof(price_str), "%s%s", title_line, price_line);
    
    lv_label_set_text(gold_price_label, price_str);
    
    // Set color based on change (entire label color)
    if (change >= 0) {
        lv_obj_set_style_text_color(gold_price_label, lv_color_hex(WIFI_CONNECTED_COLOR), LV_PART_MAIN);
    } else {
        lv_obj_set_style_text_color(gold_price_label, lv_color_hex(WIFI_DISCONNECTED_COLOR), LV_PART_MAIN);
    }
}

void clock_screen_set_picture(const lv_img_dsc_t *img)
{
    if (img == NULL) {
        return;
    }

    current_picture = img;

    if (picture_img != NULL) {
        lv_img_set_src(picture_img, current_picture);
        picture_fit_to_area(picture_img, LV_HOR_RES - 36, LV_VER_RES / 2 - 20);
        lv_obj_align(picture_img, LV_ALIGN_CENTER, 0, -10);
    }
}

void clock_screen_update_payment(const char *payment_summary, const char *raw_message)
{
    if (payment_summary != NULL && payment_summary[0] != '\0') {
        strncpy(current_payment_summary, payment_summary, sizeof(current_payment_summary) - 1);
        current_payment_summary[sizeof(current_payment_summary) - 1] = '\0';
    }

    if (raw_message != NULL && raw_message[0] != '\0') {
        strncpy(current_payment_raw, raw_message, sizeof(current_payment_raw) - 1);
        current_payment_raw[sizeof(current_payment_raw) - 1] = '\0';
    }

    if (payment_summary_label != NULL) {
        lv_label_set_text(payment_summary_label, current_payment_summary);
    }

    if (payment_raw_label != NULL) {
        lv_label_set_text(payment_raw_label, current_payment_raw);
    }
}
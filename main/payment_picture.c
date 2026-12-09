#include "payment_picture.h"

#if LV_COLOR_DEPTH != 16
#error "payment_picture.c currently expects LV_COLOR_DEPTH == 16"
#endif

#ifndef LV_ATTRIBUTE_MEM_ALIGN
#define LV_ATTRIBUTE_MEM_ALIGN
#endif

#ifndef LV_ATTRIBUTE_IMG_PAYMENT_PICTURE
#define LV_ATTRIBUTE_IMG_PAYMENT_PICTURE
#endif

#define PAYMENT_PICTURE_WIDTH 120
#define PAYMENT_PICTURE_HEIGHT 120
#define PAYMENT_PICTURE_BYTES (PAYMENT_PICTURE_WIDTH * PAYMENT_PICTURE_HEIGHT * 2)

// Default placeholder image (white square in RGB565). Replace this file
// with LVGL image-converter output to show your real picture.
const LV_ATTRIBUTE_MEM_ALIGN LV_ATTRIBUTE_IMG_PAYMENT_PICTURE uint8_t payment_picture_map[PAYMENT_PICTURE_BYTES] = {
    [0 ... (PAYMENT_PICTURE_BYTES - 1)] = 0xFF
};

const lv_img_dsc_t payment_picture = {
    .header.always_zero = 0,
    .header.w = PAYMENT_PICTURE_WIDTH,
    .header.h = PAYMENT_PICTURE_HEIGHT,
    .data_size = PAYMENT_PICTURE_BYTES,
    .header.cf = LV_IMG_CF_TRUE_COLOR,
    .data = payment_picture_map,
};

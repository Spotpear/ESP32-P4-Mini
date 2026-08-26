/*
 * SPDX-FileCopyrightText: 2026 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Test app icon: a light bulb with a grey base, 126x126 XRGB8888.
 * Filled in at runtime and kept in PSRAM (.ext_ram.bss) to spare internal RAM.
 */
#include "lvgl.h"
#include "esp_attr.h"

#ifndef LV_ATTRIBUTE_IMG_DATA
#define LV_ATTRIBUTE_IMG_DATA
#endif

/* 126x126 pixels, 4 bytes each (XRGB8888) */
static EXT_RAM_BSS_ATTR LV_ATTRIBUTE_IMG_DATA uint8_t icon_data[126 * 126 * 4];

const lv_image_dsc_t esp_brookesia_app_icon_test_126_126 = {
    .header = {
        .cf = LV_COLOR_FORMAT_XRGB8888,
        .w = 126,
        .h = 126,
    },
    .data_size = sizeof(icon_data),
    .data = icon_data,
};

/* Writes one pixel, taking the components in (B,G,R,A) order. */
static inline void put_px(int x, int y, uint8_t b, uint8_t g, uint8_t r, uint8_t a)
{
    if (x < 0 || x >= 126 || y < 0 || y >= 126) {
        return;
    }
    int idx = (y * 126 + x) * 4;
    icon_data[idx + 0] = b;
    icon_data[idx + 1] = g;
    icon_data[idx + 2] = r;
    icon_data[idx + 3] = a;
}

__attribute__((constructor)) static void icon_init(void)
{
    /* Transparent background */
    for (int i = 0; i < 126 * 126; i++) {
        icon_data[i * 4 + 3] = 0x00;
    }

    /* Bulb: yellow circle centred on (63,52), radius 34 */
    const int cx = 63, cy = 52, rr = 34;
    for (int y = cy - rr; y <= cy + rr; y++) {
        for (int x = cx - rr; x <= cx + rr; x++) {
            int dx = x - cx, dy = y - cy;
            if (dx * dx + dy * dy <= rr * rr) {
                put_px(x, y, 0x2a, 0xd8, 0xff, 0xff); /* Warm yellow (R=FF,G=D8,B=2A) */
            }
        }
    }

    /* Base: grey rectangle (x:50-76, y:84-104) with two darker thread lines */
    for (int y = 84; y <= 104; y++) {
        for (int x = 50; x <= 76; x++) {
            uint8_t v = 0x9a;
            if (y == 90 || y == 96) {
                v = 0x55; /* Thread line */
            }
            put_px(x, y, v, v, v, 0xff);
        }
    }
}

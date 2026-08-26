/*
 * SPDX-FileCopyrightText: 2026 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * USB-HUB app icon (126x126, CF4019_BGRA8888): a blue USB symbol with two
 * branch nodes on a transparent background.
 */
#include "lvgl.h"
#include "esp_attr.h"

#ifndef LV_ATTRIBUTE_IMG_DATA
#define LV_ATTRIBUTE_IMG_DATA
#endif

/* 126x126 BGRA8888 = 63504 bytes. Kept in PSRAM (.ext_ram.bss): in internal RAM
 * it eats into the pool ESP-Hosted SDIO allocates its DMA buffers from, and
 * sdio_mempool_create() then fails at boot. */
static EXT_RAM_BSS_ATTR LV_ATTRIBUTE_IMG_DATA uint8_t icon_data[126 * 126 * 4];

const lv_image_dsc_t esp_brookesia_app_icon_launcher_hub_126_126 = {
    .header = {
        .cf = LV_COLOR_FORMAT_XRGB8888,
        .w = 126,
        .h = 126,
    },
    .data_size = sizeof(icon_data),
    .data = icon_data,
};

/* Fills the icon on first use: dark blue background with a centred white glyph. */
__attribute__((constructor)) static void icon_init(void)
{
    /* Background: dark blue */
    for (int i = 0; i < 126 * 126; i++) {
        icon_data[i * 4 + 0] = 0x1A; /* B */
        icon_data[i * 4 + 1] = 0x3A; /* G */
        icon_data[i * 4 + 2] = 0x6B; /* R */
        icon_data[i * 4 + 3] = 0xFF; /* A */
    }
    /* Simplified USB symbol in the centre: white bars plus branches */
    /* Trunk: vertical line at x=63, y=20..80 */
    for (int y = 20; y < 80; y++) {
        for (int dx = -2; dx <= 2; dx++) {
            int x = 63 + dx;
            int idx = (y * 126 + x) * 4;
            icon_data[idx + 0] = 0xFF;
            icon_data[idx + 1] = 0xFF;
            icon_data[idx + 2] = 0xFF;
            icon_data[idx + 3] = 0xFF;
        }
    }
    /* Left branch: (63,50) to (40,70) */
    for (int t = 0; t <= 30; t++) {
        int x = 63 - (t * 23) / 30;
        int y = 50 + (t * 20) / 30;
        for (int dx = -2; dx <= 2; dx++) {
            for (int dy = -2; dy <= 2; dy++) {
                int xx = x + dx;
                int yy = y + dy;
                if (xx < 0 || xx >= 126 || yy < 0 || yy >= 126) continue;
                int idx = (yy * 126 + xx) * 4;
                icon_data[idx + 0] = 0xFF;
                icon_data[idx + 1] = 0xFF;
                icon_data[idx + 2] = 0xFF;
                icon_data[idx + 3] = 0xFF;
            }
        }
    }
    /* Right branch: (63,50) to (86,70) */
    for (int t = 0; t <= 30; t++) {
        int x = 63 + (t * 23) / 30;
        int y = 50 + (t * 20) / 30;
        for (int dx = -2; dx <= 2; dx++) {
            for (int dy = -2; dy <= 2; dy++) {
                int xx = x + dx;
                int yy = y + dy;
                if (xx < 0 || xx >= 126 || yy < 0 || yy >= 126) continue;
                int idx = (yy * 126 + xx) * 4;
                icon_data[idx + 0] = 0xFF;
                icon_data[idx + 1] = 0xFF;
                icon_data[idx + 2] = 0xFF;
                icon_data[idx + 3] = 0xFF;
            }
        }
    }
    /* Arrow head on top: triangle (58,20)-(68,20)-(63,10) */
    for (int y = 10; y <= 20; y++) {
        int half = (y - 10) * 5 / 10 + 1;
        for (int dx = -half; dx <= half; dx++) {
            int x = 63 + dx;
            int idx = (y * 126 + x) * 4;
            icon_data[idx + 0] = 0xFF;
            icon_data[idx + 1] = 0xFF;
            icon_data[idx + 2] = 0xFF;
            icon_data[idx + 3] = 0xFF;
        }
    }
    /* End nodes: small squares */
    for (int cy = 0; cy < 6; cy++) {
        for (int cx = 0; cx < 6; cx++) {
            /* Left node, centred on (40,73) */
            int idx = ((73 + cy) * 126 + (40 + cx - 3)) * 4;
            icon_data[idx + 0] = 0xFF;
            icon_data[idx + 1] = 0xFF;
            icon_data[idx + 2] = 0xFF;
            icon_data[idx + 3] = 0xFF;
            /* Right node, centred on (86,73) */
            idx = ((73 + cy) * 126 + (86 + cx - 3)) * 4;
            icon_data[idx + 0] = 0xFF;
            icon_data[idx + 1] = 0xFF;
            icon_data[idx + 2] = 0xFF;
            icon_data[idx + 3] = 0xFF;
        }
    }
}

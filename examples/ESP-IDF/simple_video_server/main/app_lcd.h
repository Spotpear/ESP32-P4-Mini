/*
 * SPDX-FileCopyrightText: 2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: ESPRESSIF MIT
 */
#pragma once

#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize the LCD (JD9365 10.1" MIPI-DSI panel) via BSP + PPA.
 *
 * Starts the BSP display in dummy-draw mode (LVGL does not render), registers a
 * PPA SRM client and grabs the DSI frame buffers. Backlight is turned on.
 *
 * @note bsp_display_start() also brings up the shared I2C bus (SCL=GPIO8, SDA=GPIO7).
 *       Call bsp_i2c_init() first and share its handle with the camera so both use
 *       the same bus.
 *
 * @return ESP_OK on success, error code otherwise.
 */
esp_err_t app_lcd_init(void);

/**
 * @brief Push one RGB565 camera frame to the LCD.
 *
 * Uses PPA to copy/center the frame into a DSI frame buffer, then presents it.
 * The JD9365 10.1" panel is 800x1280, matching the camera, so the frame is shown 1:1.
 *
 * @param frame  Pointer to RGB565 pixel data.
 * @param src_w  Frame width in pixels.
 * @param src_h  Frame height in pixels.
 * @return ESP_OK on success, error code otherwise.
 */
esp_err_t app_lcd_draw_rgb565(const uint8_t *frame, uint32_t src_w, uint32_t src_h);

/**
 * @brief Fill the whole LCD with a single RGB565 color (static test pattern).
 *
 * @param rgb565 The color to fill (e.g. 0xF800 red, 0x07E0 green, 0x001F blue).
 * @return ESP_OK on success, error code otherwise.
 */
esp_err_t app_lcd_fill_color(uint16_t rgb565);

#ifdef __cplusplus
}
#endif

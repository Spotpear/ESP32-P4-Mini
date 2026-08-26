/*
 * SPDX-FileCopyrightText: 2026 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Full-screen local preview. Camera RGB565 frames are written straight into the
 * LCD frame buffer through esp_lv_adapter's dummy_draw, bypassing LVGL
 * compositing. Shares the camera exclusively with camera_web_server's WiFi
 * streaming.
 */
#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Set the display rotation the preview should match, in degrees.
 *
 * Only 0, 90, 180 and 270 are accepted; anything else is ignored. The preview
 * writes straight into the panel frame buffer and so bypasses the rotation the
 * LVGL adapter applies to everything else, which is why it has to be told the
 * angle separately. Takes effect the next time the preview starts.
 */
void camera_local_preview_set_rotation(int degrees);

/**
 * @brief Start the full-screen local preview: switch to dummy_draw mode, which
 *        stops LVGL drawing, and spawn a task that writes camera frames
 *        straight into the display frame buffer.
 * @note Call camera_web_server_set_local_preview(true) first.
 */
esp_err_t camera_local_preview_start(void);

/**
 * @brief Stop the local preview: leave dummy_draw and let LVGL draw again.
 *        Blocks until the preview task has exited.
 */
void camera_local_preview_stop(void);

#ifdef __cplusplus
}
#endif

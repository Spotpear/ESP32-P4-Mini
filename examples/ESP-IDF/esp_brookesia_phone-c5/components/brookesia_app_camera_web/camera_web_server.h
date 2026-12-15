/*
 * SPDX-FileCopyrightText: 2024-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: ESPRESSIF MIT
 */

#pragma once

#include <stddef.h>
#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Camera web server runtime state (for UI display)
 */
typedef enum {
    CAM_WEB_STATE_IDLE = 0,        /*!< Not started yet */
    CAM_WEB_STATE_VIDEO_INIT,      /*!< Initializing the camera/video pipeline */
    CAM_WEB_STATE_WIFI_CONNECTING, /*!< Connecting to WiFi (STA) */
    CAM_WEB_STATE_NET_READY,       /*!< WiFi connected, camera not started yet (lazy) */
    CAM_WEB_STATE_RUNNING,         /*!< Camera pipeline and HTTP server running */
    CAM_WEB_STATE_FAILED,          /*!< Initialization failed */
} cam_web_state_t;

/**
 * @brief Start the network side only: NVS, netif, mDNS, connect WiFi (STA), static IP.
 *        The camera pipeline and HTTP server are NOT started here — call
 *        camera_web_server_start_camera() when the Camera app is opened.
 *
 * @note This call blocks while connecting to WiFi, so run it from a dedicated task,
 *       not from the LVGL/GUI task. It is safe to call only once.
 *
 * @return ESP_OK on success, otherwise an error code (the caller may keep running).
 */
esp_err_t camera_web_server_start(void);

/**
 * @brief Lazily start the camera pipeline (video init + STREAMON) and the HTTP/MJPEG
 *        server. Idempotent: returns ESP_OK immediately if already running; retries
 *        from scratch if a previous attempt failed.
 *
 * @note Blocks up to a few seconds (waits for the network to come up first), so call
 *       from a dedicated task, not from the LVGL/GUI task.
 */
esp_err_t camera_web_server_start_camera(void);

/**
 * @brief Get the current runtime state.
 */
cam_web_state_t camera_web_server_get_state(void);

/**
 * @brief Copy the device IPv4 address string (e.g. "192.168.1.23") into @p buf.
 *        Empty string if not connected yet.
 */
void camera_web_server_get_ip(char *buf, size_t len);

/**
 * @brief Get the mDNS host name the device can be reached at (e.g. "esp-web.local").
 */
const char *camera_web_server_get_hostname(void);

/* ===========================================================================
 * Interface for sharing the camera between local LCD preview and WiFi streaming
 * =========================================================================== */

/**
 * @brief Enter or leave local preview mode. With enable=true the WiFi stream
 *        stops capturing and the camera is left to the local preview;
 *        false resumes WiFi streaming.
 */
void camera_web_server_set_local_preview(bool enable);

/**
 * @brief Read the camera output frame size (RGB565). Returns false until the video pipeline is up.
 */
bool camera_web_server_get_frame_size(uint32_t *width, uint32_t *height);

/**
 * @brief Dequeue one frame for the local preview (DQBUF). On success *data
 *        points at RGB565 pixels, which must be handed back with _qbuf.
 *        Returns false when the video pipeline is not up or no frame is ready.
 */
bool camera_web_server_preview_dqbuf(uint8_t **data, uint32_t *bytesused, int *index);

/**
 * @brief Hand back a frame obtained from _dqbuf (QBUF).
 */
void camera_web_server_preview_qbuf(int index);

#ifdef __cplusplus
}
#endif

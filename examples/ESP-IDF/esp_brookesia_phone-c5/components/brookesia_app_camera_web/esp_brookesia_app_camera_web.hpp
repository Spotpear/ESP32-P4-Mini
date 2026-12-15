/*
 * SPDX-FileCopyrightText: 2023-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once

#include "lvgl.h"
#include "systems/phone/esp_brookesia_phone_app.hpp"

namespace esp_brookesia::apps {

/**
 * @brief Camera web server app. Shows a status screen (WiFi state, device IP / URL)
 *        while the camera MJPEG web server runs in the background. Open the shown
 *        URL in a browser on the same network to view the camera stream.
 */
class CameraWeb: public systems::phone::App {
public:
    /**
     * @brief Get the singleton instance of CameraWeb
     */
    static CameraWeb *requestInstance(bool use_status_bar = true, bool use_navigation_bar = true);

    ~CameraWeb();

protected:
    CameraWeb(bool use_status_bar, bool use_navigation_bar);

    bool run(void) override;
    bool back(void) override;
    bool close(void) override;

private:
    static void status_timer_cb(lv_timer_t *timer);
    void refresh_status(void);

    /* Two modes: local LCD preview and the WiFi camera info page */
    void show_local_mode(void);
    void show_wifi_mode(void);
    static void to_wifi_btn_cb(lv_event_t *e);   /* Local preview -> WiFi page */
    static void to_local_btn_cb(lv_event_t *e);  /* WiFi page -> local preview */

    /* WiFi info page */
    lv_obj_t *_wifi_page = nullptr;
    lv_obj_t *_state_label = nullptr;
    lv_obj_t *_url_label = nullptr;
    lv_obj_t *_hint_label = nullptr;
    lv_timer_t *_timer = nullptr;

    /* Local preview draws full-screen through dummy_draw, so it has no LVGL
     * canvas. _tap_area is a transparent full-screen button: tapping anywhere
     * during the preview switches back to the WiFi page. */
    lv_obj_t *_tap_area = nullptr;
    bool      _local_mode = false;

    static CameraWeb *_instance;
};

} // namespace esp_brookesia::apps

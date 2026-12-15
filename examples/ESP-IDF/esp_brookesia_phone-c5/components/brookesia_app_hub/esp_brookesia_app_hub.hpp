/*
 * SPDX-FileCopyrightText: 2026 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once

#include "lvgl.h"
#include "systems/phone/esp_brookesia_phone_app.hpp"

namespace esp_brookesia::apps {

/**
 * @brief HUB App
 *
 * Detects a USB keyboard and mouse attached through a hub:
 * - keyboard: types into the text field
 * - mouse: shows a cursor and can type by clicking the on-screen keyboard
 */
class HubApp: public systems::phone::App {
public:
    static HubApp *requestInstance(bool use_status_bar = true, bool use_navigation_bar = true);
    ~HubApp();

protected:
    HubApp(bool use_status_bar, bool use_navigation_bar);

    bool run(void) override;
    bool back(void) override;
    bool close(void) override;

private:
    /* LVGL timer callback: polls HID state and updates the UI */
    static void hid_poll_timer_cb(lv_timer_t *timer);
    void poll_hid(void);

    /* LVGL mouse input device callback */
    static void mouse_read_cb(lv_indev_t *indev, lv_indev_data_t *data);
    /* LVGL keyboard input device callback */
    static void keyboard_read_cb(lv_indev_t *indev, lv_indev_data_t *data);

    /* On-screen keyboard key callback */
    static void kb_event_cb(lv_event_t *e);

    void refresh_status(void);

    lv_obj_t *_status_label = nullptr;     /* Device connection status */
    lv_obj_t *_textarea = nullptr;          /* Text input field */
    lv_obj_t *_keyboard = nullptr;          /* On-screen keyboard widget */
    lv_obj_t *_cursor = nullptr;            /* Mouse cursor */
    lv_timer_t *_timer = nullptr;
    lv_indev_t *_mouse_indev = nullptr;
    lv_indev_t *_kbd_indev = nullptr;
    lv_group_t *_group = nullptr;

    /* Cached mouse position, read back by the LVGL indev callback */
    int16_t _mouse_x = 0;
    int16_t _mouse_y = 0;
    bool _mouse_left = false;

    static HubApp *_instance;
};

} // namespace esp_brookesia::apps

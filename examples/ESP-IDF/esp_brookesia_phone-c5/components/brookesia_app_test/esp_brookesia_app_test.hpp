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
 * @brief Hardware self-test app: cycles the WS2812 RGB LED and toggles GPIOs
 *        one by one. Triggered by a button rather than run at boot, because
 *        toggling pins disturbs the SDIO and I2C buses.
 */
class TestApp: public systems::phone::App {
public:
    static TestApp *requestInstance(bool use_status_bar = true, bool use_navigation_bar = true);
    ~TestApp();

protected:
    TestApp(bool use_status_bar, bool use_navigation_bar);

    bool run(void) override;
    bool back(void) override;
    bool close(void) override;

private:
    static void run_btn_cb(lv_event_t *e);
    static void progress_timer_cb(lv_timer_t *timer);
    void start_test(void);

    lv_obj_t *_status_label = nullptr;
    lv_timer_t *_progress_timer = nullptr;

    static TestApp *_instance;
};

} // namespace esp_brookesia::apps

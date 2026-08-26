/*
 * SPDX-FileCopyrightText: 2026 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include <math.h>
#include <stdio.h>
#include "lvgl.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "led_strip.h"
#include "esp_brookesia.hpp"
#ifdef ESP_UTILS_LOG_TAG
#   undef ESP_UTILS_LOG_TAG
#endif
#define ESP_UTILS_LOG_TAG "BS:Test"
#include "esp_lib_utils.h"
#include "esp_brookesia_app_test.hpp"

#define APP_NAME "Test"

using namespace esp_brookesia::gui;
using namespace esp_brookesia::systems;

LV_IMG_DECLARE(esp_brookesia_app_icon_test_126_126);

/*==============================================================================
 * Hardware self-test, triggered from this app's button.
 *============================================================================*/
#define TEST_RGB_LED_GPIO   GPIO_NUM_10   /* WS2812 data line */
#define TEST_RGB_LED_COUNT  1
#define TEST_GPIO_HIGH_MS   150
#define TEST_GPIO_LOW_MS    150

/* Bus pins are deliberately excluded from this list:
 *   - GPIO7/8   = touch and camera I2C (SCCB)
 *   - GPIO14-19 = SDIO link to the C6 (D0-D3/CLK/CMD)
 * Driving them makes touch I2C report errors and drops the SDIO link, which
 * takes WiFi down with it. */
static const gpio_num_t TEST_GPIO_PINS[] = {
    GPIO_NUM_2,  GPIO_NUM_3,  GPIO_NUM_4,  GPIO_NUM_5,
    GPIO_NUM_9,  GPIO_NUM_10, GPIO_NUM_11, GPIO_NUM_12,
    GPIO_NUM_13, GPIO_NUM_20, GPIO_NUM_21, GPIO_NUM_22,
    GPIO_NUM_23, GPIO_NUM_26, GPIO_NUM_27, GPIO_NUM_28, GPIO_NUM_29,
    GPIO_NUM_30, GPIO_NUM_31, GPIO_NUM_32, GPIO_NUM_33, GPIO_NUM_34,
    GPIO_NUM_37, GPIO_NUM_39, GPIO_NUM_41, GPIO_NUM_43, GPIO_NUM_45,
    GPIO_NUM_47, GPIO_NUM_49, GPIO_NUM_51, GPIO_NUM_53,
};

/* Self-test progress. The background task writes the text and sets the dirty
 * flag; a UI-side timer polls it and repaints. LVGL is never touched from the
 * background task. */
static char s_progress_text[64] = "";
static volatile bool s_progress_dirty = false;

static void report_progress(const char *text)
{
    snprintf(s_progress_text, sizeof(s_progress_text), "%s", text);
    s_progress_dirty = true;
}

static void hsv_to_rgb(float h, float s, float v, uint8_t *r, uint8_t *g, uint8_t *b)
{
    float c = v * s;
    float x = c * (1.0f - fabsf(fmodf(h / 60.0f, 2.0f) - 1.0f));
    float m = v - c;
    float rf = 0, gf = 0, bf = 0;
    if (h < 60)       { rf = c; gf = x; bf = 0; }
    else if (h < 120) { rf = x; gf = c; bf = 0; }
    else if (h < 180) { rf = 0; gf = c; bf = x; }
    else if (h < 240) { rf = 0; gf = x; bf = c; }
    else if (h < 300) { rf = x; gf = 0; bf = c; }
    else              { rf = c; gf = 0; bf = x; }
    *r = (uint8_t)((rf + m) * 255);
    *g = (uint8_t)((gf + m) * 255);
    *b = (uint8_t)((bf + m) * 255);
}

static void test_rgb_led(void)
{
    ESP_UTILS_LOGI("RGB LED test start (GPIO%d, %d LED)", TEST_RGB_LED_GPIO, TEST_RGB_LED_COUNT);

    led_strip_config_t strip_config = {};
    strip_config.strip_gpio_num = TEST_RGB_LED_GPIO;
    strip_config.max_leds = TEST_RGB_LED_COUNT;
    strip_config.led_pixel_format = LED_PIXEL_FORMAT_GRB;
    strip_config.led_model = LED_MODEL_WS2812;
    strip_config.flags.invert_out = false;

    led_strip_rmt_config_t rmt_config = {};
    rmt_config.clk_src = RMT_CLK_SRC_DEFAULT;
    rmt_config.resolution_hz = 10 * 1000 * 1000;
    rmt_config.mem_block_symbols = 64;
    rmt_config.flags.with_dma = false;

    led_strip_handle_t strip = nullptr;
    esp_err_t ret = led_strip_new_rmt_device(&strip_config, &rmt_config, &strip);
    if (ret != ESP_OK || strip == nullptr) {
        ESP_UTILS_LOGE("Create WS2812 strip failed: %s", esp_err_to_name(ret));
        return;
    }

    auto set_all = [&](uint8_t r, uint8_t g, uint8_t b) {
        for (int i = 0; i < TEST_RGB_LED_COUNT; i++) {
            led_strip_set_pixel(strip, i, r, g, b);
        }
        led_strip_refresh(strip);
    };

    report_progress("RGB LED: Red");
    set_all(255, 0, 0);
    vTaskDelay(pdMS_TO_TICKS(1000));
    report_progress("RGB LED: Green");
    set_all(0, 255, 0);
    vTaskDelay(pdMS_TO_TICKS(1000));
    report_progress("RGB LED: Blue");
    set_all(0, 0, 255);
    vTaskDelay(pdMS_TO_TICKS(1000));

    report_progress("RGB LED: Rainbow");
    for (int step = 0; step < 100; step++) {
        uint8_t r, g, b;
        hsv_to_rgb((float)step * 3.6f, 1.0f, 1.0f, &r, &g, &b);
        set_all(r, g, b);
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    led_strip_clear(strip);
    led_strip_del(strip);
    ESP_UTILS_LOGI("RGB LED test done");
}

static void test_gpio_levels(void)
{
    const int count = sizeof(TEST_GPIO_PINS) / sizeof(TEST_GPIO_PINS[0]);
    ESP_UTILS_LOGI("GPIO level test start (%d pins)", count);

    for (int i = 0; i < count; i++) {
        gpio_num_t pin = TEST_GPIO_PINS[i];

        gpio_config_t io_conf = {};
        io_conf.pin_bit_mask = (1ULL << pin);
        io_conf.mode = GPIO_MODE_OUTPUT;
        io_conf.pull_up_en = GPIO_PULLUP_DISABLE;
        io_conf.pull_down_en = GPIO_PULLDOWN_DISABLE;
        io_conf.intr_type = GPIO_INTR_DISABLE;

        if (gpio_config(&io_conf) != ESP_OK) {
            ESP_UTILS_LOGW("GPIO%d config failed, skip", pin);
            continue;
        }

        char buf[48];
        snprintf(buf, sizeof(buf), "GPIO%d -> HIGH then LOW", (int)pin);
        ESP_UTILS_LOGI("%s", buf);
        report_progress(buf);
        gpio_set_level(pin, 1);
        vTaskDelay(pdMS_TO_TICKS(TEST_GPIO_HIGH_MS));
        gpio_set_level(pin, 0);
        vTaskDelay(pdMS_TO_TICKS(TEST_GPIO_LOW_MS));
    }
    ESP_UTILS_LOGI("GPIO level test done");
}

static volatile bool s_test_running = false;

static void hw_test_task(void *arg)
{
    (void)arg;
    test_rgb_led();
    test_gpio_levels();
    report_progress("Self-test done.");
    ESP_UTILS_LOGI("Hardware self-test finished.");
    s_test_running = false;
    vTaskDelete(NULL);
}

/*==============================================================================
 * Brookesia App
 *============================================================================*/
namespace esp_brookesia::apps {

TestApp *TestApp::_instance = nullptr;

TestApp *TestApp::requestInstance(bool use_status_bar, bool use_navigation_bar)
{
    if (_instance == nullptr) {
        _instance = new TestApp(use_status_bar, use_navigation_bar);
    }
    return _instance;
}

TestApp::TestApp(bool use_status_bar, bool use_navigation_bar):
    App(APP_NAME, &esp_brookesia_app_icon_test_126_126, true, use_status_bar, use_navigation_bar)
{
}

TestApp::~TestApp()
{
}

void TestApp::run_btn_cb(lv_event_t *e)
{
    TestApp *self = static_cast<TestApp *>(lv_event_get_user_data(e));
    if (self != nullptr) {
        self->start_test();
    }
}

/* Runs in the LVGL task, so it can safely push the progress text written by the
 * background self-test onto the screen. */
void TestApp::progress_timer_cb(lv_timer_t *timer)
{
    TestApp *self = static_cast<TestApp *>(lv_timer_get_user_data(timer));
    if (self != nullptr && self->_status_label != nullptr && s_progress_dirty) {
        s_progress_dirty = false;
        lv_label_set_text(self->_status_label, s_progress_text);
    }
}

void TestApp::start_test(void)
{
    if (s_test_running) {
        return;
    }
    s_test_running = true;
    if (_status_label) {
        lv_label_set_text(_status_label,
                          "Running self-test...\n"
                          "RGB LED sweep + GPIO toggle.\n"
                          "(I2C / SDIO pins are skipped,\n"
                          "so WiFi & touch keep working.)");
    }
    if (xTaskCreate(hw_test_task, "hw_test", 4096, NULL, 3, NULL) != pdPASS) {
        s_test_running = false;
    }
}

bool TestApp::run(void)
{
    ESP_UTILS_LOGD("Run");

    lv_obj_t *scr = lv_scr_act();
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x10141A), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

    lv_obj_t *cont = lv_obj_create(scr);
    lv_obj_remove_style_all(cont);
    lv_obj_set_size(cont, LV_PCT(100), LV_PCT(100));
    lv_obj_set_flex_flow(cont, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(cont, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(cont, 18, 0);
    lv_obj_set_style_pad_all(cont, 16, 0);

    lv_obj_t *img = lv_image_create(cont);
    lv_image_set_src(img, &esp_brookesia_app_icon_test_126_126);

    lv_obj_t *title = lv_label_create(cont);
    lv_label_set_text(title, "Hardware Self-Test");
    lv_obj_set_style_text_color(title, lv_color_white(), 0);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_24, 0);

    _status_label = lv_label_create(cont);
    lv_label_set_long_mode(_status_label, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(_status_label, LV_PCT(90));
    lv_obj_set_style_text_align(_status_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(_status_label, lv_palette_main(LV_PALETTE_GREY), 0);
    lv_label_set_text(_status_label,
                      "Press the button to run the\n"
                      "RGB LED + GPIO self-test.\n"
                      "(I2C/SDIO pins skipped; safe to run.)");

    lv_obj_t *run_btn = lv_button_create(cont);
    lv_obj_set_size(run_btn, 260, 80);
    lv_obj_add_event_cb(run_btn, run_btn_cb, LV_EVENT_CLICKED, this);
    {
        lv_obj_t *l = lv_label_create(run_btn);
        lv_label_set_text(l, "Run Test");
        lv_obj_set_style_text_font(l, &lv_font_montserrat_24, 0);
        lv_obj_center(l);
    }

    /* Polls progress every 100 ms and refreshes the status label. The core
     * reclaims the timer when it closes the app. */
    _progress_timer = lv_timer_create(progress_timer_cb, 100, this);

    return true;
}

bool TestApp::close(void)
{
    ESP_UTILS_LOGD("Close");
    /* Only clear the pointers; the core reclaims the UI objects and timers. A
     * null _status_label is what tells the progress timer to skip repainting. */
    _status_label = nullptr;
    _progress_timer = nullptr;
    return true;
}

bool TestApp::back(void)
{
    ESP_UTILS_LOGD("Back");
    ESP_UTILS_CHECK_FALSE_RETURN(notifyCoreClosed(), false, "Notify core closed failed");
    return true;
}

ESP_UTILS_REGISTER_PLUGIN_WITH_CONSTRUCTOR(systems::base::App, TestApp, APP_NAME, []()
{
    return std::shared_ptr<TestApp>(TestApp::requestInstance(), [](TestApp * p) {});
})

} // namespace esp_brookesia::apps

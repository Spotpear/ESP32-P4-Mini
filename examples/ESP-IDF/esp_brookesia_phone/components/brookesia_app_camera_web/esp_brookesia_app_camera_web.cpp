/*
 * SPDX-FileCopyrightText: 2023-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "lvgl.h"
#include "esp_brookesia.hpp"
#ifdef ESP_UTILS_LOG_TAG
#   undef ESP_UTILS_LOG_TAG
#endif
#define ESP_UTILS_LOG_TAG "BS:CameraWeb"
#include "esp_lib_utils.h"
#include <string.h>
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "camera_web_server.h"
#include "camera_local_preview.h"
#include "esp_brookesia_app_camera_web.hpp"

#define APP_NAME "Camera"

using namespace std;
using namespace esp_brookesia::gui;
using namespace esp_brookesia::systems;

LV_IMG_DECLARE(esp_brookesia_app_icon_launcher_camera_126_126);

namespace esp_brookesia::apps {

CameraWeb *CameraWeb::_instance = nullptr;

CameraWeb *CameraWeb::requestInstance(bool use_status_bar, bool use_navigation_bar)
{
    if (_instance == nullptr) {
        _instance = new CameraWeb(use_status_bar, use_navigation_bar);
    }
    return _instance;
}

CameraWeb::CameraWeb(bool use_status_bar, bool use_navigation_bar):
    App(APP_NAME, &esp_brookesia_app_icon_launcher_camera_126_126, true, use_status_bar, use_navigation_bar)
{
}

CameraWeb::~CameraWeb()
{
}

/* Lazy camera startup: the pipeline and HTTP server come up only when the
 * Camera app is opened. camera_web_server_start_camera() blocks for several
 * seconds, so it has to run in its own task. */
static void camera_start_task(void *arg)
{
    (void)arg;
    esp_err_t ret = camera_web_server_start_camera();
    if (ret != ESP_OK) {
        ESP_UTILS_LOGE("camera_web_server_start_camera failed: 0x%x", ret);
    }
    vTaskDelete(NULL);
}

void CameraWeb::status_timer_cb(lv_timer_t *timer)
{
    CameraWeb *app = static_cast<CameraWeb *>(lv_timer_get_user_data(timer));
    if (app != nullptr) {
        app->refresh_status();
    }
}

void CameraWeb::refresh_status(void)
{
    if (_state_label == nullptr || _url_label == nullptr || _hint_label == nullptr) {
        return;
    }

    cam_web_state_t state = camera_web_server_get_state();
    char ip[16] = "";
    camera_web_server_get_ip(ip, sizeof(ip));
    const char *host = camera_web_server_get_hostname();

    switch (state) {
    case CAM_WEB_STATE_IDLE:
        lv_label_set_text(_state_label, "Status: starting...");
        lv_obj_set_style_text_color(_state_label, lv_palette_main(LV_PALETTE_GREY), 0);
        lv_label_set_text(_url_label, "");
        lv_label_set_text(_hint_label, "Initializing camera and network");
        break;
    case CAM_WEB_STATE_VIDEO_INIT:
        lv_label_set_text(_state_label, "Status: initializing camera...");
        lv_obj_set_style_text_color(_state_label, lv_palette_main(LV_PALETTE_AMBER), 0);
        lv_label_set_text(_url_label, "");
        lv_label_set_text(_hint_label, "Please wait");
        break;
    case CAM_WEB_STATE_WIFI_CONNECTING:
        lv_label_set_text(_state_label, "Status: connecting WiFi...");
        lv_obj_set_style_text_color(_state_label, lv_palette_main(LV_PALETTE_AMBER), 0);
        lv_label_set_text(_url_label, "");
        lv_label_set_text(_hint_label, "Connecting to the configured WiFi network");
        break;
    case CAM_WEB_STATE_NET_READY:
        lv_label_set_text(_state_label, "Status: starting camera...");
        lv_obj_set_style_text_color(_state_label, lv_palette_main(LV_PALETTE_AMBER), 0);
        lv_label_set_text(_url_label, "");
        lv_label_set_text(_hint_label, "Network ready, camera starting");
        break;
    case CAM_WEB_STATE_RUNNING:
        lv_label_set_text(_state_label, "Status: online");
        lv_obj_set_style_text_color(_state_label, lv_palette_main(LV_PALETTE_GREEN), 0);
        lv_label_set_text_fmt(_url_label, "http://%s\nhttp://%s", ip, host);
        lv_label_set_text(_hint_label, "Open the URL above in a browser\non the same network to view the camera");
        break;
    case CAM_WEB_STATE_FAILED:
    default:
        lv_label_set_text(_state_label, "Status: failed");
        lv_obj_set_style_text_color(_state_label, lv_palette_main(LV_PALETTE_RED), 0);
        lv_label_set_text(_url_label, "");
        lv_label_set_text(_hint_label, "Check WiFi credentials / camera wiring\nSee serial log for details");
        break;
    }
}

void CameraWeb::to_wifi_btn_cb(lv_event_t *e)
{
    CameraWeb *self = static_cast<CameraWeb *>(lv_event_get_user_data(e));
    if (self != nullptr) {
        self->show_wifi_mode();
    }
}

void CameraWeb::to_local_btn_cb(lv_event_t *e)
{
    CameraWeb *self = static_cast<CameraWeb *>(lv_event_get_user_data(e));
    if (self != nullptr) {
        self->show_local_mode();
    }
}

/* Switch to full-screen local LCD preview: hide the WiFi page, enable the
 * full-screen tap area used to switch back, and enter dummy_draw. */
void CameraWeb::show_local_mode(void)
{
    _local_mode = true;
    if (_wifi_page) lv_obj_add_flag(_wifi_page, LV_OBJ_FLAG_HIDDEN);
    if (_tap_area) {
        lv_obj_remove_flag(_tap_area, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(_tap_area);   /* On top, so it receives taps */
    }

    camera_web_server_set_local_preview(true);   /* Pause WiFi capture */
    /* Starting the preview can fail, so on failure fall straight back to the
     * WiFi page rather than leaving WiFi capture paused with nothing drawing. */
    if (camera_local_preview_start() != ESP_OK) {
        show_wifi_mode();
    }
}

/* Switch back to the WiFi camera page: leave dummy_draw, resume WiFi streaming
 * and show the info page. */
void CameraWeb::show_wifi_mode(void)
{
    _local_mode = false;
    camera_local_preview_stop();                 /* Leave dummy_draw, let LVGL draw */
    camera_web_server_set_local_preview(false);  /* Resume WiFi capture */

    if (_tap_area)  lv_obj_add_flag(_tap_area, LV_OBJ_FLAG_HIDDEN);
    if (_wifi_page) lv_obj_remove_flag(_wifi_page, LV_OBJ_FLAG_HIDDEN);
    refresh_status();
}

bool CameraWeb::run(void)
{
    ESP_UTILS_LOGD("Run");

    lv_obj_t *scr = lv_scr_act();
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x10141A), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

    lv_obj_t *root = lv_obj_create(scr);
    lv_obj_remove_style_all(root);
    lv_obj_set_size(root, LV_PCT(100), LV_PCT(100));
    lv_obj_remove_flag(root, LV_OBJ_FLAG_SCROLLABLE);

    /* ---------- Local preview: full-screen dummy_draw, no LVGL canvas ----------
     * camera_local_preview writes frames straight into the display frame buffer,
     * so all that is needed here is a transparent full-screen tap area. Under
     * dummy_draw LVGL does not paint and the button is invisible, but touch
     * still works, so tapping anywhere returns to the WiFi page. */
    _tap_area = lv_button_create(root);
    lv_obj_remove_style_all(_tap_area);
    lv_obj_set_size(_tap_area, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_opa(_tap_area, LV_OPA_TRANSP, 0);
    lv_obj_add_event_cb(_tap_area, to_wifi_btn_cb, LV_EVENT_CLICKED, this);

    /* ---------- WiFi info page, hidden initially ---------- */
    _wifi_page = lv_obj_create(root);
    lv_obj_remove_style_all(_wifi_page);
    lv_obj_set_size(_wifi_page, LV_PCT(100), LV_PCT(100));
    lv_obj_set_flex_flow(_wifi_page, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(_wifi_page, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(_wifi_page, 14, 0);
    lv_obj_set_style_pad_all(_wifi_page, 16, 0);

    lv_obj_t *img = lv_image_create(_wifi_page);
    lv_image_set_src(img, &esp_brookesia_app_icon_launcher_camera_126_126);

    lv_obj_t *title = lv_label_create(_wifi_page);
    lv_label_set_text(title, "Camera Web Server");
    lv_obj_set_style_text_color(title, lv_color_white(), 0);

    _state_label = lv_label_create(_wifi_page);
    lv_obj_set_style_text_color(_state_label, lv_palette_main(LV_PALETTE_GREY), 0);

    _url_label = lv_label_create(_wifi_page);
    lv_label_set_long_mode(_url_label, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(_url_label, LV_PCT(90));
    lv_obj_set_style_text_align(_url_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(_url_label, lv_color_white(), 0);

    _hint_label = lv_label_create(_wifi_page);
    lv_label_set_long_mode(_hint_label, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(_hint_label, LV_PCT(90));
    lv_obj_set_style_text_align(_hint_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(_hint_label, lv_palette_main(LV_PALETTE_GREY), 0);

    lv_obj_t *btn_local = lv_button_create(_wifi_page);
    lv_obj_set_size(btn_local, 260, 72);
    lv_obj_add_event_cb(btn_local, to_local_btn_cb, LV_EVENT_CLICKED, this);
    {
        lv_obj_t *l = lv_label_create(btn_local);
        lv_label_set_text(l, "Local Camera");            /* English: no CJK font is linked in */
        lv_obj_set_style_text_font(l, &lv_font_montserrat_24, 0);
        lv_obj_center(l);
    }

    refresh_status();

    /* Recorded resource: auto-cleaned by the core when the app closes */
    _timer = lv_timer_create(status_timer_cb, 1000, this);

    /* Start the camera now, in a background task. Repeat calls are harmless,
     * and a failure is simply retried the next time the app is opened. */
    if (xTaskCreate(camera_start_task, "cam_start", 8192, nullptr, 4, nullptr) != pdPASS) {
        ESP_UTILS_LOGE("Failed to create camera start task");
    }

    /* Open in local preview; the preview task waits for frames on its own. */
    show_local_mode();

    return true;
}

bool CameraWeb::close(void)
{
    ESP_UTILS_LOGD("Close");

    /* Stop the local preview first so dummy_draw is off and LVGL is drawing
     * again, then resume WiFi streaming. */
    camera_local_preview_stop();
    camera_web_server_set_local_preview(false);

    /* Only clear the pointers; the core reclaims the LVGL objects and timers. */
    _wifi_page = nullptr;
    _state_label = nullptr;
    _url_label = nullptr;
    _hint_label = nullptr;
    _timer = nullptr;
    _tap_area = nullptr;
    _local_mode = false;

    return true;
}

bool CameraWeb::back(void)
{
    ESP_UTILS_LOGD("Back");

    ESP_UTILS_CHECK_FALSE_RETURN(notifyCoreClosed(), false, "Notify core closed failed");

    return true;
}

ESP_UTILS_REGISTER_PLUGIN_WITH_CONSTRUCTOR(systems::base::App, CameraWeb, APP_NAME, []()
{
    return std::shared_ptr<CameraWeb>(CameraWeb::requestInstance(), [](CameraWeb * p) {});
})

} // namespace esp_brookesia::apps

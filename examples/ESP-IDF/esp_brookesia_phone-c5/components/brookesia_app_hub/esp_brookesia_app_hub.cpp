/*
 * SPDX-FileCopyrightText: 2026 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "lvgl.h"
#include "esp_brookesia.hpp"
#ifdef ESP_UTILS_LOG_TAG
#   undef ESP_UTILS_LOG_TAG
#endif
#define ESP_UTILS_LOG_TAG "BS:Hub"
#include "esp_lib_utils.h"
#include "hub_hid.h"
#include "esp_brookesia_app_hub.hpp"

#define APP_NAME "HUB"

using namespace std;
using namespace esp_brookesia::gui;
using namespace esp_brookesia::systems;

LV_IMG_DECLARE(esp_brookesia_app_icon_launcher_hub_126_126);

namespace esp_brookesia::apps {

HubApp *HubApp::_instance = nullptr;

HubApp *HubApp::requestInstance(bool use_status_bar, bool use_navigation_bar)
{
    if (_instance == nullptr) {
        _instance = new HubApp(use_status_bar, use_navigation_bar);
    }
    return _instance;
}

HubApp::HubApp(bool use_status_bar, bool use_navigation_bar):
    App(APP_NAME, &esp_brookesia_app_icon_launcher_hub_126_126, true, use_status_bar, use_navigation_bar)
{
}

HubApp::~HubApp()
{
}

/*------------------------------------------------------------
 * LVGL mouse input device callback
 *----------------------------------------------------------*/
void HubApp::mouse_read_cb(lv_indev_t *indev, lv_indev_data_t *data)
{
    HubApp *self = static_cast<HubApp *>(lv_indev_get_user_data(indev));
    if (self == nullptr) {
        return;
    }
    data->point.x = self->_mouse_x;
    data->point.y = self->_mouse_y;
    data->state = self->_mouse_left ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

/*------------------------------------------------------------
 * LVGL keyboard input device callback
 *----------------------------------------------------------*/
void HubApp::keyboard_read_cb(lv_indev_t *indev, lv_indev_data_t *data)
{
    HubApp *self = static_cast<HubApp *>(lv_indev_get_user_data(indev));
    if (self == nullptr) {
        return;
    }
    hub_hid_keyboard_event_t ev;
    if (hub_hid_get_keyboard_event(&ev)) {
        /* Map the HID keycode onto an LVGL keycode. */
        uint32_t lv_key = 0;
        bool shift = (ev.modifier & (HID_LEFT_SHIFT | HID_RIGHT_SHIFT)) != 0;

        if (ev.key_code >= HID_KEY_A && ev.key_code <= HID_KEY_Z) {
            lv_key = shift ? ('A' + (ev.key_code - HID_KEY_A)) : ('a' + (ev.key_code - HID_KEY_A));
        } else if (ev.key_code >= HID_KEY_1 && ev.key_code <= HID_KEY_9) {
            lv_key = '1' + (ev.key_code - HID_KEY_1);
        } else if (ev.key_code == HID_KEY_0) {
            lv_key = '0';
        } else if (ev.key_code == HID_KEY_ENTER) {
            lv_key = LV_KEY_ENTER;
        } else if (ev.key_code == HID_KEY_DEL) {
            lv_key = LV_KEY_BACKSPACE;
        } else if (ev.key_code == HID_KEY_SPACE) {
            lv_key = ' ';
        } else if (ev.key_code == HID_KEY_TAB) {
            lv_key = LV_KEY_NEXT;
        } else if (ev.key_code == HID_KEY_MINUS) {
            lv_key = shift ? '_' : '-';
        } else if (ev.key_code == HID_KEY_EQUAL) {
            lv_key = shift ? '+' : '=';
        } else if (ev.key_code == HID_KEY_OPEN_BRACKET) {
            lv_key = shift ? '{' : '[';
        } else if (ev.key_code == HID_KEY_CLOSE_BRACKET) {
            lv_key = shift ? '}' : ']';
        } else if (ev.key_code == HID_KEY_BACK_SLASH) {
            lv_key = shift ? '|' : '\\';
        } else if (ev.key_code == HID_KEY_COLON) {
            lv_key = shift ? ':' : ';';
        } else if (ev.key_code == HID_KEY_QUOTE) {
            lv_key = shift ? '"' : '\'';
        } else if (ev.key_code == HID_KEY_TILDE) {
            lv_key = shift ? '~' : '`';
        } else if (ev.key_code == HID_KEY_LESS) {
            lv_key = shift ? '<' : ',';
        } else if (ev.key_code == HID_KEY_GREATER) {
            lv_key = shift ? '>' : '.';
        } else if (ev.key_code == HID_KEY_SLASH) {
            lv_key = shift ? '?' : '/';
        }

        if (lv_key != 0) {
            data->key = lv_key;
            data->state = ev.pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
        }
    }
}

/*------------------------------------------------------------
 * On-screen keyboard widget event callback; mouse clicks type through it too
 *----------------------------------------------------------*/
void HubApp::kb_event_cb(lv_event_t *e)
{
    lv_obj_t *kb = static_cast<lv_obj_t *>(lv_event_get_target(e));
    lv_obj_t *ta = static_cast<lv_obj_t *>(lv_event_get_user_data(e));
    if (kb == nullptr || ta == nullptr) {
        return;
    }
    uint32_t btn_id = lv_keyboard_get_selected_button(kb);
    if (btn_id == 0) {
        return;
    }
    const char *txt = lv_keyboard_get_button_text(kb, btn_id);
    if (txt == nullptr) {
        return;
    }
    if (strcmp(txt, LV_SYMBOL_BACKSPACE) == 0) {
        lv_textarea_delete_char(ta);
    } else if (strcmp(txt, LV_SYMBOL_NEW_LINE) == 0) {
        lv_textarea_add_char(ta, '\n');
    } else if (strcmp(txt, "ABC") == 0 || strcmp(txt, "1#") == 0 || strcmp(txt, "Enter") == 0) {
        /* Mode switching is handled inside the LVGL keyboard widget. */
    } else {
        for (const char *p = txt; *p; p++) {
            lv_textarea_add_char(ta, (uint32_t)*p);
        }
    }
}

/*------------------------------------------------------------
 * HID polling timer callback
 *----------------------------------------------------------*/
void HubApp::hid_poll_timer_cb(lv_timer_t *timer)
{
    HubApp *self = static_cast<HubApp *>(lv_timer_get_user_data(timer));
    if (self != nullptr) {
        self->poll_hid();
    }
}

void HubApp::poll_hid(void)
{
    /* Read mouse data. */
    hub_hid_mouse_data_t mouse;
    if (hub_hid_get_mouse(&mouse)) {
        _mouse_x = (int16_t)mouse.x;
        _mouse_y = (int16_t)mouse.y;
        _mouse_left = mouse.left_button;
        /* The cursor is deliberately not moved here. The position is reported
         * to LVGL through mouse_read_cb, and lv_indev_set_cursor moves the
         * cursor object and clears its previous position, which is what keeps
         * it from smearing across multi-buffered frames. */
    }

    /* Refresh the device status label. */
    refresh_status();
}

void HubApp::refresh_status(void)
{
    if (_status_label == nullptr) {
        return;
    }
    hub_hid_status_t st = hub_hid_get_status();
    char buf[64];
    snprintf(buf, sizeof(buf), "Keyboard: %s  |  Mouse: %s",
             st.keyboard_connected ? "Connected" : "Not connected",
             st.mouse_connected ? "Connected" : "Not connected");
    lv_label_set_text(_status_label, buf);
    lv_obj_set_style_text_color(_status_label,
        (st.keyboard_connected || st.mouse_connected) ? lv_palette_main(LV_PALETTE_GREEN) : lv_palette_main(LV_PALETTE_GREY),
        0);
}

/*------------------------------------------------------------
 * App::run() - build the UI
 *----------------------------------------------------------*/
bool HubApp::run(void)
{
    ESP_UTILS_LOGD("Run");

    /* Bring up the HID driver. */
    esp_err_t ret = hub_hid_init();
    if (ret != ESP_OK) {
        ESP_UTILS_LOGE("hub_hid_init failed: %s", esp_err_to_name(ret));
    }

    lv_obj_t *scr = lv_scr_act();
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x10141A), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

    /* Root container */
    lv_obj_t *cont = lv_obj_create(scr);
    lv_obj_remove_style_all(cont);
    lv_obj_set_size(cont, LV_PCT(100), LV_PCT(100));
    lv_obj_set_flex_flow(cont, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(cont, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(cont, 8, 0);
    lv_obj_set_style_pad_all(cont, 12, 0);

    /* Title */
    lv_obj_t *title = lv_label_create(cont);
    lv_label_set_text(title, "USB HUB - Keyboard & Mouse");
    lv_obj_set_style_text_color(title, lv_color_white(), 0);

    /* Device status */
    _status_label = lv_label_create(cont);
    lv_obj_set_style_text_color(_status_label, lv_palette_main(LV_PALETTE_GREY), 0);

    /* Text input field */
    _textarea = lv_textarea_create(cont);
    lv_obj_set_width(_textarea, LV_PCT(95));
    lv_obj_set_height(_textarea, 180);
    lv_textarea_set_placeholder_text(_textarea, "Type with USB keyboard or click virtual keyboard with mouse...");
    lv_textarea_set_text(_textarea, "");
    lv_obj_set_style_bg_color(_textarea, lv_color_hex(0x1E242E), 0);
    lv_obj_set_style_border_color(_textarea, lv_palette_main(LV_PALETTE_BLUE), 0);
    lv_obj_set_style_text_color(_textarea, lv_color_white(), 0);

    /* On-screen keyboard widget, clickable with the mouse */
    _keyboard = lv_keyboard_create(cont);
    lv_obj_set_width(_keyboard, LV_PCT(100));
    lv_keyboard_set_mode(_keyboard, LV_KEYBOARD_MODE_TEXT_LOWER);
    lv_obj_set_style_bg_color(_keyboard, lv_color_hex(0x1A1F28), 0);
    lv_obj_set_style_text_color(_keyboard, lv_color_white(), 0);

    /* Binding the keyboard to the textarea is enough: lv_keyboard's built-in
     * handler inserts characters on key click, including mouse clicks, and
     * handles backspace, newline, case and symbol-mode switching. Adding an
     * extra insert callback on top would type every character twice. */
    lv_keyboard_set_textarea(_keyboard, _textarea);

    /* Mouse cursor, kept on the top layer */
    _cursor = lv_obj_create(scr);
    lv_obj_remove_style_all(_cursor);
    lv_obj_set_size(_cursor, 16, 16);
    lv_obj_set_style_radius(_cursor, 8, 0);
    lv_obj_set_style_bg_color(_cursor, lv_palette_main(LV_PALETTE_RED), 0);
    lv_obj_set_style_bg_opa(_cursor, LV_OPA_80, 0);
    lv_obj_set_style_border_color(_cursor, lv_color_white(), 0);
    lv_obj_set_style_border_width(_cursor, 2, 0);
    lv_obj_set_pos(_cursor, _mouse_x, _mouse_y);
    lv_obj_add_flag(_cursor, LV_OBJ_FLAG_FLOATING);
    lv_obj_clear_flag(_cursor, LV_OBJ_FLAG_SCROLLABLE);

    /* Register the LVGL mouse input device. */
    _mouse_indev = lv_indev_create();
    lv_indev_set_type(_mouse_indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(_mouse_indev, mouse_read_cb);
    lv_indev_set_user_data(_mouse_indev, this);
    /* Attach the cursor object to the input device. */
    lv_indev_set_cursor(_mouse_indev, _cursor);

    /* Register the LVGL keyboard input device. */
    _kbd_indev = lv_indev_create();
    lv_indev_set_type(_kbd_indev, LV_INDEV_TYPE_KEYPAD);
    lv_indev_set_read_cb(_kbd_indev, keyboard_read_cb);
    lv_indev_set_user_data(_kbd_indev, this);

    /* Create the focus group and add the textarea to it. */
    _group = lv_group_create();
    lv_group_add_obj(_group, _textarea);
    lv_indev_set_group(_kbd_indev, _group);

    /* Initial status refresh */
    refresh_status();

    /* Polling timer: reads HID state every 20 ms. */
    _timer = lv_timer_create(hid_poll_timer_cb, 20, this);

    return true;
}

bool HubApp::close(void)
{
    ESP_UTILS_LOGD("Close");

    /* Shut the USB host down on leave so its resources, DMA buffers included,
     * are only held while the app is open. */
    hub_hid_deinit();

    _status_label = nullptr;
    _textarea = nullptr;
    _keyboard = nullptr;

    /* Stop the HID polling timer; it would otherwise keep firing after close. */
    if (_timer) {
        lv_timer_delete(_timer);
        _timer = nullptr;
    }

    /* Destroy the input devices and the group. Order matters: the indev is
     * deleted before the cursor object it references. */
    if (_mouse_indev) {
        lv_indev_delete(_mouse_indev);
        _mouse_indev = nullptr;
    }
    if (_kbd_indev) {
        lv_indev_delete(_kbd_indev);
        _kbd_indev = nullptr;
    }
    if (_group) {
        lv_group_delete(_group);
        _group = nullptr;
    }

    /* The cursor lives on lv_scr_act(), not in the app content container, so
     * the core does not reclaim it. Without this delete it stays on screen
     * after returning to the launcher. */
    if (_cursor) {
        lv_obj_delete(_cursor);
        _cursor = nullptr;
    }

    return true;
}

bool HubApp::back(void)
{
    ESP_UTILS_LOGD("Back");
    ESP_UTILS_CHECK_FALSE_RETURN(notifyCoreClosed(), false, "Notify core closed failed");
    return true;
}

ESP_UTILS_REGISTER_PLUGIN_WITH_CONSTRUCTOR(systems::base::App, HubApp, APP_NAME, []()
{
    return std::shared_ptr<HubApp>(HubApp::requestInstance(), [](HubApp * p) {});
})

} // namespace esp_brookesia::apps

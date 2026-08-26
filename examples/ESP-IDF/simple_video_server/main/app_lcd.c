/*
 * SPDX-FileCopyrightText: 2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: ESPRESSIF MIT
 *
 * LCD display side, adapted from example 11_video_lcd_display.
 */
#include <string.h>
#include "app_lcd.h"
#include "esp_log.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_cache.h"
#include "esp_private/esp_cache_private.h"
#include "driver/ppa.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_mipi_dsi.h"
#include "bsp/esp-bsp.h"
#include "bsp/display.h"
#include "lvgl.h"
#include "esp_lv_adapter.h"

#define ALIGN_UP(num, align) (((num) + ((align) - 1)) & ~((align) - 1))

static const char *TAG = "app_lcd";

static esp_lcd_panel_handle_t s_panel;
static lv_display_t *s_disp;
static ppa_client_handle_t s_ppa;
static size_t s_cache_line;
static void *s_lcd_buffer[CONFIG_BSP_LCD_DPI_BUFFER_NUMS];
static uint8_t s_buf_index;

static void calc_input_offset(uint32_t src_w, uint32_t src_h,
                              uint32_t dst_w, uint32_t dst_h,
                              uint32_t *offset_x, uint32_t *offset_y)
{
    *offset_x = (src_w > dst_w) ? (src_w - dst_w) / 2 : 0;
    *offset_y = (src_h > dst_h) ? (src_h - dst_h) / 2 : 0;
    if ((*offset_x + dst_w) > src_w) {
        *offset_x = 0;
    }
    if ((*offset_y + dst_h) > src_h) {
        *offset_y = 0;
    }
}

esp_err_t app_lcd_init(void)
{
    s_disp = bsp_display_start();
    ESP_RETURN_ON_FALSE(s_disp, ESP_FAIL, TAG, "bsp_display_start failed");
    bsp_display_backlight_on();

    /* Let us blit camera frames directly; LVGL does not draw. */
    ESP_RETURN_ON_ERROR(esp_lv_adapter_set_dummy_draw(s_disp, true), TAG, "set dummy draw failed");

    s_panel = bsp_display_get_panel_handle();
    ESP_RETURN_ON_FALSE(s_panel, ESP_FAIL, TAG, "get panel handle failed");

    ppa_client_config_t ppa_cfg = {
        .oper_type = PPA_OPERATION_SRM,
    };
    ESP_RETURN_ON_ERROR(ppa_register_client(&ppa_cfg, &s_ppa), TAG, "ppa register failed");
    ESP_RETURN_ON_ERROR(esp_cache_get_alignment(MALLOC_CAP_SPIRAM, &s_cache_line), TAG, "cache align failed");

    ESP_RETURN_ON_ERROR(esp_lcd_dpi_panel_get_frame_buffer(s_panel, CONFIG_BSP_LCD_DPI_BUFFER_NUMS,
                        &s_lcd_buffer[0], &s_lcd_buffer[1], &s_lcd_buffer[2]),
                        TAG, "get frame buffer failed");

    ESP_LOGI(TAG, "LCD ready: %dx%d, %d DSI frame buffers", BSP_LCD_H_RES, BSP_LCD_V_RES, CONFIG_BSP_LCD_DPI_BUFFER_NUMS);
    return ESP_OK;
}

esp_err_t app_lcd_fill_color(uint16_t rgb565)
{
    const uint32_t dst_w = BSP_LCD_H_RES;
    const uint32_t dst_h = BSP_LCD_V_RES;
    uint16_t *fb = (uint16_t *)s_lcd_buffer[0];

    for (uint32_t i = 0; i < dst_w * dst_h; i++) {
        fb[i] = rgb565;
    }
    esp_cache_msync(s_lcd_buffer[0], ALIGN_UP(dst_w * dst_h * 2, s_cache_line), ESP_CACHE_MSYNC_FLAG_DIR_C2M);

    return esp_lv_adapter_dummy_draw_blit(s_disp, 0, 0, dst_w, dst_h, s_lcd_buffer[0], true);
}

esp_err_t app_lcd_draw_rgb565(const uint8_t *frame, uint32_t src_w, uint32_t src_h)
{
    const uint32_t dst_w = BSP_LCD_H_RES;
    const uint32_t dst_h = BSP_LCD_V_RES;

    uint32_t in_off_x = 0, in_off_y = 0;
    calc_input_offset(src_w, src_h, dst_w, dst_h, &in_off_x, &in_off_y);

    uint32_t block_w = (src_w > dst_w) ? dst_w : src_w;
    uint32_t block_h = (src_h > dst_h) ? dst_h : src_h;

    uint8_t idx = s_buf_index;

    ppa_srm_oper_config_t srm = {
        .in.buffer = frame,
        .in.pic_w = src_w,
        .in.pic_h = src_h,
        .in.block_w = block_w,
        .in.block_h = block_h,
        .in.block_offset_x = in_off_x,
        .in.block_offset_y = in_off_y,
        .in.srm_cm = PPA_SRM_COLOR_MODE_RGB565,

        .out.buffer = s_lcd_buffer[idx],
        .out.buffer_size = ALIGN_UP(dst_w * dst_h * 2, s_cache_line),
        .out.pic_w = dst_w,
        .out.pic_h = dst_h,
        .out.block_offset_x = 0,
        .out.block_offset_y = 0,
        .out.srm_cm = PPA_SRM_COLOR_MODE_RGB565,

        .rotation_angle = PPA_SRM_ROTATION_ANGLE_0,
        .scale_x = 1,
        .scale_y = 1,
        .mirror_x = 0,
        .mirror_y = 0,
        .rgb_swap = 0,
        .byte_swap = 0,
        .mode = PPA_TRANS_MODE_BLOCKING,
    };
    ESP_RETURN_ON_ERROR(ppa_do_scale_rotate_mirror(s_ppa, &srm), TAG, "ppa srm failed");

    uint32_t draw_w = (src_w > dst_w) ? dst_w : src_w;
    uint32_t draw_h = (src_h > dst_h) ? dst_h : src_h;

    esp_err_t ret = esp_lv_adapter_dummy_draw_blit(s_disp, 0, 0, draw_w, draw_h, s_lcd_buffer[idx], true);

    s_buf_index = (s_buf_index + 1) % CONFIG_BSP_LCD_DPI_BUFFER_NUMS;
    return ret;
}

/*
 * SPDX-FileCopyrightText: 2026 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "lvgl.h"
#include "bsp/esp32_p4_platform.h"
#include "esp_lv_adapter.h"
#include "driver/ppa.h"
#include "camera_web_server.h"
#include "camera_local_preview.h"

static const char *TAG = "cam_preview";

static TaskHandle_t   s_task    = NULL;
static volatile bool  s_running = false;
static lv_display_t  *s_disp    = NULL;
static uint32_t       s_w       = 0;   /* Camera frame size */
static uint32_t       s_h       = 0;

/* When the camera frame does not match the panel, for example OV5647 at
 * 800x1280 on a 480x800 panel, the P4 PPA crops and scales in hardware to fill
 * the screen. PPA scaling factors move in steps of 1/16, so the factor is
 * rounded up to the next 1/16 and the source crop window derived back from it.
 * Cropping is centred, which keeps the aspect ratio intact. */
static bool                s_need_scale = false;
static ppa_client_handle_t s_ppa     = NULL;
static uint8_t            *s_out_buf = NULL;   /* PPA output, panel-sized, zeroed for the borders */
static size_t              s_out_buf_size = 0;
static float               s_scale   = 1.0f;
static uint32_t            s_crop_w, s_crop_h, s_crop_x, s_crop_y; /* Source crop window */
static uint32_t            s_out_x, s_out_y;                        /* Centring offset on the panel */
static uint16_t            s_bg_rgb565 = 0;                         /* Colour the panel is repainted with on exit */
static int                 s_rotation_deg = 0;                      /* Display rotation the preview has to match */
static ppa_srm_rotation_angle_t s_ppa_angle = PPA_SRM_ROTATION_ANGLE_0;

void camera_local_preview_set_rotation(int degrees)
{
    switch (degrees) {
    case 0:
    case 90:
    case 180:
    case 270:
        s_rotation_deg = degrees;
        break;
    default:
        ESP_LOGE(TAG, "unsupported rotation %d, keeping %d", degrees, s_rotation_deg);
        break;
    }
}

static void preview_scaler_free(void)
{
    if (s_ppa != NULL) {
        ppa_unregister_client(s_ppa);
        s_ppa = NULL;
    }
    if (s_out_buf != NULL) {
        heap_caps_free(s_out_buf);
        s_out_buf = NULL;
    }
    s_need_scale = false;
}

/* Called once the first frame has arrived. The camera only reports its frame
 * size after the pipeline is running, so querying any earlier can fail and
 * leave the geometry wrong. */
static bool preview_setup_geometry(void)
{
    const uint32_t dw = BSP_LCD_H_RES;
    const uint32_t dh = BSP_LCD_V_RES;

    if (!camera_web_server_get_frame_size(&s_w, &s_h) || s_w == 0 || s_h == 0) {
        ESP_LOGE(TAG, "camera frame size unknown after first frame");
        return false;
    }

    /* Panel-sized scratch buffer, allocated for every path: the scaler renders
     * into it, and leaving the preview repaints the panel through it. DMA
     * buffers in PSRAM must be aligned to the 128-byte L2 cache line. */
    s_out_buf_size = (size_t)dw * dh * 2;
    s_out_buf = heap_caps_aligned_calloc(128, 1, s_out_buf_size, MALLOC_CAP_SPIRAM);
    if (s_out_buf == NULL) {
        ESP_LOGE(TAG, "no PSRAM for %u-byte preview buffer", (unsigned)s_out_buf_size);
        return false;
    }

    if (s_rotation_deg == 0 && s_w == dw && s_h == dh) {
        s_need_scale = false;
        ESP_LOGI(TAG, "camera %ux%u matches panel, direct blit", (unsigned)s_w, (unsigned)s_h);
        return true;
    }

    /* PPA turns the frame the same way the adapter turns LVGL's output, so the
     * preview ends up the same way up as the rest of the UI. Its angle runs
     * counter-clockwise, hence 360 minus the display rotation. */
    const bool swap = (s_rotation_deg == 90 || s_rotation_deg == 270);
    switch (s_rotation_deg) {
    case 90:  s_ppa_angle = PPA_SRM_ROTATION_ANGLE_270; break;
    case 180: s_ppa_angle = PPA_SRM_ROTATION_ANGLE_180; break;
    case 270: s_ppa_angle = PPA_SRM_ROTATION_ANGLE_90;  break;
    default:  s_ppa_angle = PPA_SRM_ROTATION_ANGLE_0;   break;
    }

    /* Crop and scale are worked out before the turn, so the target is the panel
     * with its sides swapped whenever the frame gets turned a quarter circle. */
    const uint32_t tw = swap ? dh : dw;
    const uint32_t th = swap ? dw : dh;

    /* Fill the screen: take the larger of the two required scale factors and
     * round it up to a whole 1/16 so no border is left, then derive the source
     * crop window from it and centre it. The excess is cropped, not stretched. */
    uint32_t s16_w = (16 * tw + s_w - 1) / s_w;
    uint32_t s16_h = (16 * th + s_h - 1) / s_h;
    uint32_t s16 = (s16_w > s16_h) ? s16_w : s16_h;
    if (s16 < 1) {
        s16 = 1;
    }
    s_scale = (float)s16 / 16.0f;

    s_crop_w = (tw * 16) / s16;
    s_crop_h = (th * 16) / s16;
    if (s_crop_w > s_w) s_crop_w = s_w;
    if (s_crop_h > s_h) s_crop_h = s_h;
    s_crop_w &= ~1u;   /* Keep the crop window on even boundaries */
    s_crop_h &= ~1u;
    s_crop_x = (s_w - s_crop_w) / 2;
    s_crop_y = (s_h - s_crop_h) / 2;

    /* Output size after scaling, truncated the same way the PPA driver does it
     * internally. A 1-2 px shortfall is centred and left as a black border. */
    uint32_t out_w = (s_crop_w * s16) / 16;
    uint32_t out_h = (s_crop_h * s16) / 16;
    if (out_w > tw) out_w = tw;
    if (out_h > th) out_h = th;

    /* The block offsets address the turned block inside the panel, so its sides
     * swap here too. */
    uint32_t blk_w = swap ? out_h : out_w;
    uint32_t blk_h = swap ? out_w : out_h;
    if (blk_w > dw) blk_w = dw;
    if (blk_h > dh) blk_h = dh;
    s_out_x = (dw - blk_w) / 2;
    s_out_y = (dh - blk_h) / 2;

    /* PPA only writes the scaled block, so the rest of the buffer stays as
     * allocated and shows up as a black border. */
    ppa_client_config_t ppa_cfg = {
        .oper_type = PPA_OPERATION_SRM,
    };
    esp_err_t ret = ppa_register_client(&ppa_cfg, &s_ppa);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "PPA client register failed: %s", esp_err_to_name(ret));
        heap_caps_free(s_out_buf);
        s_out_buf = NULL;
        return false;
    }

    s_need_scale = true;
    ESP_LOGI(TAG, "PPA: camera %ux%u crop %ux%u@(%u,%u) x%.4f rot %d -> block %ux%u@(%u,%u) on %ux%u panel",
             (unsigned)s_w, (unsigned)s_h,
             (unsigned)s_crop_w, (unsigned)s_crop_h, (unsigned)s_crop_x, (unsigned)s_crop_y,
             (double)s_scale, s_rotation_deg, (unsigned)blk_w, (unsigned)blk_h,
             (unsigned)s_out_x, (unsigned)s_out_y, (unsigned)dw, (unsigned)dh);
    return true;
}

/* Samples the active screen background, as RGB565, for the exit repaint.
 *
 * Called while starting the preview, from the UI task, which already holds the
 * LVGL lock. Sampling it on the way out instead would mean the preview task
 * asking for a lock the UI task holds while it waits for that very preview task
 * to finish, which can only time out. */
static void preview_sample_screen_bg(void)
{
    s_bg_rgb565 = 0;

    if (bsp_display_lock(300) == ESP_OK) {
        lv_obj_t *scr = lv_screen_active();
        if (scr != NULL) {
            s_bg_rgb565 = lv_color_to_u16(lv_obj_get_style_bg_color(scr, LV_PART_MAIN));
        }
        bsp_display_unlock();
    }
}

/* Overwrites the whole panel before LVGL takes over again.
 *
 * dpi_panel_draw_bitmap() always writes into the frame buffer the panel is
 * currently scanning out, so every preview frame lands in that one buffer. The
 * adapter later treats it as its front buffer and, in TRIPLE_PARTIAL mode,
 * copies whatever LVGL did not redraw out of it into the next frame. Any region
 * no LVGL object paints over would therefore keep showing camera pixels.
 *
 * Only ever called from the preview task. The blit waits on the panel with no
 * timeout and serialises against the other blits through the adapter's
 * dummy-draw lock, so calling it from the UI task would hang that task for as
 * long as the preview task is stuck anywhere, DQBUF included. */
static void preview_repaint_panel(void)
{
    if (s_disp == NULL || s_out_buf == NULL) {
        return;
    }

    uint16_t  *px = (uint16_t *)s_out_buf;
    size_t     n  = s_out_buf_size / sizeof(uint16_t);
    for (size_t i = 0; i < n; i++) {
        px[i] = s_bg_rgb565;
    }

    /* Still in dummy_draw here; the blit is refused once it is turned off.
     *
     * Deliberately not waiting for completion. A waiting blit parks the caller
     * on a task notification with no timeout, and the adapter drops the pending
     * waiter when dummy_draw is switched off, so a stop() that times out while
     * this blit is in flight would strand this task forever. The copy lands in
     * the frame buffer either way; at worst LVGL's first frame after the
     * handover overlaps it. */
    esp_lv_adapter_dummy_draw_blit(s_disp, 0, 0, BSP_LCD_H_RES, BSP_LCD_V_RES, s_out_buf, false);
}

/* Hands drawing back to LVGL after dummy_draw has been enabled. Non-blocking,
 * so it is safe to call from the UI task even while the preview task is wedged. */
static void preview_restore_lvgl(void)
{
    if (s_disp == NULL) {
        return;
    }

    if (bsp_display_lock(300) == ESP_OK) {
        esp_lv_adapter_set_dummy_draw(s_disp, false);
        lv_obj_invalidate(lv_screen_active());
        bsp_display_unlock();
    } else {
        esp_lv_adapter_set_dummy_draw(s_disp, false);
    }
}

static void preview_task(void *arg)
{
    (void)arg;
    /* Give the WiFi stream a moment to finish QBUF on any frame still in
     * flight, so the two paths never call DQBUF concurrently. */
    vTaskDelay(pdMS_TO_TICKS(150));

    bool geometry_ready = false;
    uint32_t n_ok = 0, n_fail = 0, n_ppa_err = 0;
    uint32_t last_log = xTaskGetTickCount();

    while (s_running) {
        uint8_t *data = NULL;
        uint32_t len  = 0;
        int      index = -1;

        if (camera_web_server_preview_dqbuf(&data, &len, &index)) {
            if (!geometry_ready) {
                if (!preview_setup_geometry()) {
                    /* Geometry or resource setup failed: hand the frame back,
                     * restore LVGL and exit so the UI stays usable. */
                    camera_web_server_preview_qbuf(index);
                    ESP_LOGE(TAG, "preview setup failed, restoring UI");
                    preview_restore_lvgl();
                    s_running = false;
                    geometry_ready = false;
                    break;
                }
                geometry_ready = true;
            }

            if (data != NULL && s_disp != NULL) {
                if (s_need_scale) {
                    ppa_srm_oper_config_t op = {
                        .in = {
                            .buffer         = data,
                            .pic_w          = s_w,
                            .pic_h          = s_h,
                            .block_w        = s_crop_w,
                            .block_h        = s_crop_h,
                            .block_offset_x = s_crop_x,
                            .block_offset_y = s_crop_y,
                            .srm_cm         = PPA_SRM_COLOR_MODE_RGB565,
                        },
                        .out = {
                            .buffer         = s_out_buf,
                            .buffer_size    = (uint32_t)s_out_buf_size,
                            .pic_w          = BSP_LCD_H_RES,
                            .pic_h          = BSP_LCD_V_RES,
                            .block_offset_x = s_out_x,
                            .block_offset_y = s_out_y,
                            .srm_cm         = PPA_SRM_COLOR_MODE_RGB565,
                        },
                        .rotation_angle = s_ppa_angle,
                        .scale_x        = s_scale,
                        .scale_y        = s_scale,
                        .mode           = PPA_TRANS_MODE_BLOCKING,
                    };
                    esp_err_t ret = ppa_do_scale_rotate_mirror(s_ppa, &op);
                    /* In blocking mode the input has been consumed by the time
                     * this returns, so the frame goes back immediately and the
                     * camera spends less time short of buffers. */
                    camera_web_server_preview_qbuf(index);
                    index = -1;
                    if (ret == ESP_OK) {
                        esp_lv_adapter_dummy_draw_blit(s_disp, 0, 0,
                                                       BSP_LCD_H_RES, BSP_LCD_V_RES,
                                                       s_out_buf, true);
                        n_ok++;
                    } else {
                        if (n_ppa_err++ == 0) {
                            ESP_LOGE(TAG, "PPA scale failed: %s", esp_err_to_name(ret));
                        }
                    }
                } else {
                    /* Sizes match, so the frame goes out as-is. wait=true holds
                     * until the blit completes, which paces the loop. */
                    esp_lv_adapter_dummy_draw_blit(s_disp, 0, 0, s_w, s_h, data, true);
                    n_ok++;
                }
            }
            if (index >= 0) {
                camera_web_server_preview_qbuf(index);
            }
        } else {
            n_fail++;
            vTaskDelay(pdMS_TO_TICKS(30)); /* Video not up yet, or no frame ready */
        }

        if (xTaskGetTickCount() - last_log >= pdMS_TO_TICKS(1000)) {
            ESP_LOGI(TAG, "preview: ok=%u fail=%u ppa_err=%u",
                     (unsigned)n_ok, (unsigned)n_fail, (unsigned)n_ppa_err);
            n_ok = 0;
            n_fail = 0;
            n_ppa_err = 0;
            last_log = xTaskGetTickCount();
        }
    }

    /* Last thing the task does while it still owns the panel: wipe the camera
     * frames out of the frame buffer. Skipped when the geometry never resolved,
     * because then nothing was ever drawn. */
    if (geometry_ready) {
        preview_repaint_panel();
    }

    /* Released here rather than from the stop path, so the scaler and its
     * buffer cannot be freed while this task is still using them. */
    preview_scaler_free();

    s_task = NULL;
    vTaskDelete(NULL);
}

esp_err_t camera_local_preview_start(void)
{
    if (s_running) {
        return ESP_OK;
    }

    /* A previous run that stop() gave up waiting for is still winding down. It
     * still owns the scaler, the output buffer and the panel, and it clears
     * s_task on its way out, so a second task started now would have those
     * freed underneath it and would leave stop() unable to tell the two apart.
     * Refuse instead; the caller falls back to the WiFi page and the next
     * attempt succeeds once the old task is gone. */
    if (s_task != NULL) {
        ESP_LOGW(TAG, "previous preview task has not exited yet, not starting another");
        return ESP_ERR_INVALID_STATE;
    }

    s_disp = lv_display_get_default();
    if (s_disp == NULL) {
        ESP_LOGE(TAG, "no default display");
        return ESP_FAIL;
    }

    /* Enter dummy_draw: LVGL stops drawing and the frame buffer is written
     * directly from here. Frame size and scaling geometry are resolved in the
     * task once the first frame arrives. */
    preview_sample_screen_bg();

    if (bsp_display_lock(300) == ESP_OK) {
        esp_lv_adapter_set_dummy_draw(s_disp, true);
        bsp_display_unlock();
    } else {
        esp_lv_adapter_set_dummy_draw(s_disp, true);
    }

    s_running = true;
    if (xTaskCreate(preview_task, "cam_preview", 4096, NULL, 4, &s_task) != pdPASS) {
        s_running = false;
        esp_lv_adapter_set_dummy_draw(s_disp, false);
        s_disp = NULL;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

void camera_local_preview_stop(void)
{
    if (!s_running && s_task == NULL) {
        s_disp = NULL;
        return;
    }

    s_running = false;

    /* Wait for the task to leave the loop, so nothing writes to the frame
     * buffer afterwards. It can sit in a blocking DQBUF for a while when the
     * camera has not produced a frame yet, hence the generous bound. */
    for (int i = 0; i < 100 && s_task != NULL; i++) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    if (s_task != NULL) {
        /* Still stuck. Hand drawing back to LVGL anyway so the UI stays alive,
         * and leave the task's resources alone: it frees them when it unblocks,
         * and this runs on the UI task, which must not block here. */
        ESP_LOGW(TAG, "preview task still running, releasing the display anyway");
    }

    preview_restore_lvgl();
    s_disp = NULL;
    ESP_LOGI(TAG, "local preview stopped");
}

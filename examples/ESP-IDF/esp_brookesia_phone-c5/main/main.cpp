/*
 * SPDX-FileCopyrightText: 2023-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: CC0-1.0
 */

#include "bsp/esp-bsp.h"
#include "esp_brookesia.hpp"
#include "boost/thread.hpp"
#include <math.h>
#include <atomic>
#include "driver/gpio.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "led_strip.h"
#include "camera_web_server.h"
#include "camera_local_preview.h"
#include "esp_system.h"
#ifdef ESP_UTILS_LOG_TAG
#undef ESP_UTILS_LOG_TAG
#endif
#define ESP_UTILS_LOG_TAG "Main"
#include "esp_lib_utils.h"

using namespace esp_brookesia;
using namespace esp_brookesia::gui;
using namespace esp_brookesia::systems::phone;

constexpr bool EXAMPLE_SHOW_MEM_INFO = false;

/*==============================================================================
 * Display rotation, in degrees. Only 0 / 90 / 180 / 270 are valid; the value is
 * used directly as an esp_lv_adapter_rotation_t. Panels here are natively
 * portrait, so 90 or 270 turns the UI landscape. Everything downstream follows
 * from this one value: UI resolution, stylesheet, touch axes, tear-avoidance
 * mode and the rotation the camera preview applies to its frames.
 *============================================================================*/
#define EXAMPLE_DISPLAY_ROTATION_DEG    0

/*==============================================================================
 * Backlight level, in percent. Driven through the I2C power chip on the DSI
 * adapter board (address 0x45, register 0x96), not a PWM pin.
 *
 * Corner backlight bleed on the small ST7701S panels is very visible against a
 * dark UI and scales with the level, so those run dimmed. The 10.1" panel does
 * not need that and runs at full brightness.
 *============================================================================*/
#if defined(CONFIG_BSP_LCD_TYPE_480_800_4_3_INCH_A) || defined(CONFIG_BSP_LCD_TYPE_480_800_4_INCH_A)
#  define EXAMPLE_DISPLAY_BRIGHTNESS_PERCENT  60
#else
#  define EXAMPLE_DISPLAY_BRIGHTNESS_PERCENT  100
#endif

/* At 90/270 the width and height LVGL sees are swapped relative to the panel. */
#if   (EXAMPLE_DISPLAY_ROTATION_DEG == 0) || (EXAMPLE_DISPLAY_ROTATION_DEG == 180)
#  define EXAMPLE_UI_H_RES   BSP_LCD_H_RES
#  define EXAMPLE_UI_V_RES   BSP_LCD_V_RES
#elif (EXAMPLE_DISPLAY_ROTATION_DEG == 90) || (EXAMPLE_DISPLAY_ROTATION_DEG == 270)
#  define EXAMPLE_UI_H_RES   BSP_LCD_V_RES
#  define EXAMPLE_UI_V_RES   BSP_LCD_H_RES
#else
#  error "EXAMPLE_DISPLAY_ROTATION_DEG must be 0, 90, 180 or 270"
#endif

/*==============================================================================
 * Touch transform matching the rotation above. The controller always reports in
 * the panel's own portrait frame, and nothing downstream rotates it: the LVGL
 * adapter only scales touch coordinates, so without this the axes stay portrait
 * while LVGL expects landscape, and every point lands outside the screen.
 *
 * esp_lcd_touch applies mirror_x, then mirror_y, then swap_xy, and the mirrors
 * use x_max/y_max, which the BSP keeps in panel-native orientation. So the
 * mirror happens in panel space and only the swap moves the axes over.
 *
 * The adapter maps an LVGL point to the panel as
 *   90 : panel_x = BSP_LCD_H_RES-1 - lv_y,  panel_y = lv_x
 *   270: panel_x = lv_y,                    panel_y = BSP_LCD_V_RES-1 - lv_x
 * and these flags are the inverse of that.
 *============================================================================*/
/*==============================================================================
 * Tear-avoidance mode. Rotation selects a different flush implementation in the
 * LVGL adapter: TRIPLE_PARTIAL rotates every dirty rectangle on its own, so a
 * busy frame fires many small PPA transactions, while TRIPLE_FULL rotates the
 * whole frame in one. Both want three frame buffers, which rotation requires
 * regardless, so CONFIG_BSP_LCD_DPI_BUFFER_NUMS must stay at 3.
 *
 * Rotated output has been seen to lock the LVGL task up under the per-rectangle
 * path, hence the split. If a rotated build still locks up, the other modes to
 * try here are DOUBLE_DIRECT and NONE.
 *============================================================================*/
#if (EXAMPLE_DISPLAY_ROTATION_DEG == 0)
#  define EXAMPLE_TEAR_AVOID_MODE  ESP_LV_ADAPTER_TEAR_AVOID_MODE_TRIPLE_PARTIAL
#else
#  define EXAMPLE_TEAR_AVOID_MODE  ESP_LV_ADAPTER_TEAR_AVOID_MODE_TRIPLE_FULL
#endif

#if   (EXAMPLE_DISPLAY_ROTATION_DEG == 90)
#  define EXAMPLE_TOUCH_SWAP_XY    1
#  define EXAMPLE_TOUCH_MIRROR_X   1
#  define EXAMPLE_TOUCH_MIRROR_Y   0
#elif (EXAMPLE_DISPLAY_ROTATION_DEG == 180)
#  define EXAMPLE_TOUCH_SWAP_XY    0
#  define EXAMPLE_TOUCH_MIRROR_X   1
#  define EXAMPLE_TOUCH_MIRROR_Y   1
#elif (EXAMPLE_DISPLAY_ROTATION_DEG == 270)
#  define EXAMPLE_TOUCH_SWAP_XY    1
#  define EXAMPLE_TOUCH_MIRROR_X   0
#  define EXAMPLE_TOUCH_MIRROR_Y   1
#else
#  define EXAMPLE_TOUCH_SWAP_XY    0
#  define EXAMPLE_TOUCH_MIRROR_X   0
#  define EXAMPLE_TOUCH_MIRROR_Y   0
#endif

/*==============================================================================
 * Brookesia stylesheet selected from the UI resolution. BSP_LCD_H_RES and
 * BSP_LCD_V_RES come from the panel chosen in menuconfig, under
 * Board Support Package(ESP32-P4) -> Display -> Select LCD type.
 * Left undefined when no stylesheet matches, in which case Phone falls back to
 * its built-in default.
 *============================================================================*/
#if   (EXAMPLE_UI_H_RES == 320)  && (EXAMPLE_UI_V_RES == 240)
#  define EXAMPLE_PHONE_STYLESHEET   STYLESHEET_320_240_DARK
#elif (EXAMPLE_UI_H_RES == 320)  && (EXAMPLE_UI_V_RES == 480)
#  define EXAMPLE_PHONE_STYLESHEET   STYLESHEET_320_480_DARK
#elif (EXAMPLE_UI_H_RES == 480)  && (EXAMPLE_UI_V_RES == 480)
#  define EXAMPLE_PHONE_STYLESHEET   STYLESHEET_480_480_DARK
#elif (EXAMPLE_UI_H_RES == 480)  && (EXAMPLE_UI_V_RES == 800)
#  define EXAMPLE_PHONE_STYLESHEET   STYLESHEET_480_800_DARK
#elif (EXAMPLE_UI_H_RES == 800)  && (EXAMPLE_UI_V_RES == 480)
#  define EXAMPLE_PHONE_STYLESHEET   STYLESHEET_800_480_DARK
#elif (EXAMPLE_UI_H_RES == 720)  && (EXAMPLE_UI_V_RES == 1280)
#  define EXAMPLE_PHONE_STYLESHEET   STYLESHEET_720_1280_DARK
#elif (EXAMPLE_UI_H_RES == 800)  && (EXAMPLE_UI_V_RES == 1280)
#  define EXAMPLE_PHONE_STYLESHEET   STYLESHEET_800_1280_DARK
#elif (EXAMPLE_UI_H_RES == 1024) && (EXAMPLE_UI_V_RES == 600)
#  define EXAMPLE_PHONE_STYLESHEET   STYLESHEET_1024_600_DARK
#elif (EXAMPLE_UI_H_RES == 1280) && (EXAMPLE_UI_V_RES == 800)
#  define EXAMPLE_PHONE_STYLESHEET   STYLESHEET_1280_800_DARK
#endif

/*==============================================================================
 * Boot self-test indicator: an RGB LED cycles red -> green -> blue -> rainbow
 * from its own task. It depends on neither the display, the network nor the
 * camera, so it keeps blinking even if display init hangs and never returns.
 * Once all three subsystems report success the LED finishes the current cycle,
 * goes dark and releases the RMT channel. If any of them fails, or never
 * reaches a verdict, the cycle repeats indefinitely.
 *============================================================================*/
#define BOOT_RGB_LED_GPIO       GPIO_NUM_10   /* WS2812 data line */
#define BOOT_RGB_LED_COUNT      1
#define BOOT_COLOR_HOLD_MS      1000          /* Dwell time per solid colour */
#define BOOT_RAINBOW_STEPS      100
#define BOOT_RAINBOW_STEP_MS    20            /* Rainbow phase lasts 100*20 = 2s */
#define BOOT_CYCLE_GAP_MS       300           /* Dark gap so repeats are visible */
#define BOOT_STRIPE_COUNT       12            /* Rainbow bars drawn on screen */
#define BOOT_SCREEN_FOLLOW_MS   100           /* Screen-follows-LED refresh period */
#define BOOT_NET_WAIT_MAX_MS    20000         /* Cap on waiting for the network verdict */

/* 诊断用：把网络(cam_web → example_connect → esp_hosted SDIO)推迟这么多毫秒再启动。
 * 目的：触摸在 3.5s 左右、SDIO 数据通路一打开就开始批量 I2C 失败，之后总线被
 * 彻底拉死（连 IDF 的硬件清总线都救不回来）。延迟 10s 后如果触摸在这 10s 内
 * 完全正常、到点立刻全挂，就证明因果链是 SDIO 在物理层打断了 I2C，而不是软件
 * 时序。定位完改回 0 即可。 */
#define DIAG_NET_START_DELAY_MS  10000
#define BOOT_CHECK_CAMERA       0          /* 0 leaves the camera uninitialised at boot */

/* Length of one cycle; the screen must follow along for at least this long. */
#define BOOT_CYCLE_MS  (BOOT_COLOR_HOLD_MS * 3 + BOOT_RAINBOW_STEPS * BOOT_RAINBOW_STEP_MS)

/* Self-test results. Each flag is published one-way by a single task, so plain
 * volatile bools are enough and no lock is needed. */
static volatile bool s_display_ok = false;
static volatile bool s_wifi_ok = false;
static volatile bool s_camera_ok = false;
static volatile bool s_net_check_done = false;   /* Network verdict is in */
static volatile bool s_boot_check_done = false;  /* All three verdicts are in */

/* Current LED colour; the screen mirrors it. */
static volatile uint32_t s_boot_color = 0;

/* True during the rainbow phase. The screen then shows static rainbow bars
 * instead of repainting on every LED step. */
static volatile bool s_boot_rainbow_phase = false;

static led_strip_handle_t s_boot_strip = nullptr;

static void boot_led_init(void)
{
    led_strip_config_t strip_config = {};
    strip_config.strip_gpio_num = BOOT_RGB_LED_GPIO;
    strip_config.max_leds = BOOT_RGB_LED_COUNT;
    strip_config.led_pixel_format = LED_PIXEL_FORMAT_GRB;
    strip_config.led_model = LED_MODEL_WS2812;
    strip_config.flags.invert_out = false;

    led_strip_rmt_config_t rmt_config = {};
    rmt_config.clk_src = RMT_CLK_SRC_DEFAULT;
    rmt_config.resolution_hz = 10 * 1000 * 1000;
    rmt_config.mem_block_symbols = 64;
    rmt_config.flags.with_dma = false;

    esp_err_t ret = led_strip_new_rmt_device(&strip_config, &rmt_config, &s_boot_strip);
    if (ret != ESP_OK) {
        ESP_UTILS_LOGE("Create boot WS2812 strip failed: %s", esp_err_to_name(ret));
        s_boot_strip = nullptr;
    }
}

/* s_boot_color is updated even when the strip could not be created, so the
 * screen still cycles through the colours. */
static void boot_led_set(uint8_t r, uint8_t g, uint8_t b)
{
    s_boot_color = ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;

    if (s_boot_strip == nullptr) {
        return;
    }
    for (int i = 0; i < BOOT_RGB_LED_COUNT; i++) {
        led_strip_set_pixel(s_boot_strip, i, r, g, b);
    }
    led_strip_refresh(s_boot_strip);
}

/* Releases the RMT channel; the Test app rebuilds the strip on the same pin. */
static void boot_led_deinit(void)
{
    if (s_boot_strip == nullptr) {
        return;
    }
    led_strip_clear(s_boot_strip);
    led_strip_del(s_boot_strip);
    s_boot_strip = nullptr;
}

static void boot_hsv_to_rgb(float h, float s, float v, uint8_t *r, uint8_t *g, uint8_t *b)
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

static void boot_led_rainbow(void)
{
    for (int step = 0; step < BOOT_RAINBOW_STEPS; step++) {
        uint8_t r, g, b;
        boot_hsv_to_rgb((float)step * (360.0f / BOOT_RAINBOW_STEPS), 1.0f, 1.0f, &r, &g, &b);
        boot_led_set(r, g, b);
        vTaskDelay(pdMS_TO_TICKS(BOOT_RAINBOW_STEP_MS));
    }
}

static bool boot_self_test_passed(void)
{
    return s_boot_check_done && s_display_ok && s_wifi_ok && s_camera_ok;
}

/* Dedicated task: red -> green -> blue -> rainbow, repeating until all three
 * self-tests pass. */
static void boot_led_task(void *arg)
{
    boot_led_init();

    while (true) {
        boot_led_set(255, 0, 0);
        vTaskDelay(pdMS_TO_TICKS(BOOT_COLOR_HOLD_MS));
        boot_led_set(0, 255, 0);
        vTaskDelay(pdMS_TO_TICKS(BOOT_COLOR_HOLD_MS));
        boot_led_set(0, 0, 255);
        vTaskDelay(pdMS_TO_TICKS(BOOT_COLOR_HOLD_MS));

        s_boot_rainbow_phase = true;
        boot_led_rainbow();
        s_boot_rainbow_phase = false;

        if (boot_self_test_passed()) {
            break;
        }

        boot_led_set(0, 0, 0);
        vTaskDelay(pdMS_TO_TICKS(BOOT_CYCLE_GAP_MS));
    }

    boot_led_set(0, 0, 0);
    boot_led_deinit();
    ESP_UTILS_LOGI("Boot self-test passed, RGB LED released");

    vTaskDelete(nullptr);
}

/* Fills the screen by recolouring the active screen background. The real UI
 * replaces it once phone->begin() runs. */
static void boot_screen_fill(uint32_t rgb_hex)
{
    if (!s_display_ok) {
        return;
    }
    if (bsp_display_lock(1000) != ESP_OK) {
        ESP_UTILS_LOGE("Lock display failed, skip boot color 0x%06x", (unsigned)rgb_hex);
        return;
    }
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_hex(rgb_hex), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    bsp_display_unlock();
}

/* Screen content for the rainbow phase: static horizontal bars, built once so
 * the whole screen does not flash on every step. */
static lv_obj_t *s_boot_stripes = nullptr;

static void boot_screen_show_stripes(void)
{
    if (!s_display_ok || (s_boot_stripes != nullptr)) {
        return;
    }
    if (bsp_display_lock(1000) != ESP_OK) {
        ESP_UTILS_LOGE("Lock display failed, skip boot stripes");
        return;
    }

    lv_obj_t *cont = lv_obj_create(lv_screen_active());
    lv_obj_remove_style_all(cont);
    lv_obj_remove_flag(cont, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(cont, LV_PCT(100), LV_PCT(100));
    lv_obj_set_flex_flow(cont, LV_FLEX_FLOW_COLUMN);

    for (int i = 0; i < BOOT_STRIPE_COUNT; i++) {
        uint8_t r, g, b;
        boot_hsv_to_rgb((float)i * (360.0f / BOOT_STRIPE_COUNT), 1.0f, 1.0f, &r, &g, &b);

        lv_obj_t *bar = lv_obj_create(cont);
        lv_obj_remove_style_all(bar);
        lv_obj_remove_flag(bar, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_width(bar, LV_PCT(100));
        lv_obj_set_flex_grow(bar, 1);
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(bar, lv_color_hex(((uint32_t)r << 16) | ((uint32_t)g << 8) | b), 0);
    }

    s_boot_stripes = cont;
    bsp_display_unlock();
}

static void boot_screen_hide_stripes(void)
{
    if (s_boot_stripes == nullptr) {
        return;
    }
    if (bsp_display_lock(1000) != ESP_OK) {
        ESP_UTILS_LOGE("Lock display failed, keep boot stripes");
        return;
    }

    lv_obj_delete(s_boot_stripes);
    s_boot_stripes = nullptr;
    bsp_display_unlock();
}

/* Mirrors the LED on the screen: a solid fill during the red/green/blue phases,
 * static rainbow bars during the rainbow phase. Runs for at least one full cycle
 * and then returns as soon as the network verdict is in. When the display failed
 * to start every draw here is a no-op and this degrades to a plain wait. */
static void boot_screen_follow_led(void)
{
    uint32_t elapsed = 0;
    uint32_t shown = 0xFFFFFFFF;

    while (elapsed < BOOT_NET_WAIT_MAX_MS) {
        if (s_boot_rainbow_phase) {
            boot_screen_show_stripes();
            shown = 0xFFFFFFFF;   /* Force one solid repaint when the rainbow ends */
        } else {
            boot_screen_hide_stripes();

            uint32_t color = s_boot_color;
            if (color != shown) {
                boot_screen_fill(color);
                shown = color;
            }
        }

        vTaskDelay(pdMS_TO_TICKS(BOOT_SCREEN_FOLLOW_MS));
        elapsed += BOOT_SCREEN_FOLLOW_MS;

        if ((elapsed >= BOOT_CYCLE_MS) && s_net_check_done) {
            break;
        }
    }

    boot_screen_hide_stripes();   /* Leave the screen clean before the UI is built */
}

/*==============================================================================
 * UI stall detector.
 *
 * When the LVGL task blocks on something it never gets back, the symptom is a
 * frozen picture and nothing else: no panic, no reboot, and no task watchdog
 * either, because a blocked task burns no CPU and the idle task keeps feeding
 * the watchdog. This pairs a heartbeat driven from the LVGL task with an
 * observer that dumps every task's state once the heartbeat stops, which is
 * what identifies the task that is stuck and what it is stuck on.
 *============================================================================*/
#define UI_STALL_POLL_MS       500
#define UI_STALL_REPORT_MS     5000
#define UI_STALL_DUMP_BYTES    3072

static std::atomic<uint32_t> s_ui_heartbeat{0};

static void ui_stall_monitor_task(void *arg)
{
    (void)arg;

    uint32_t last_beat  = 0;
    uint32_t stalled_ms = 0;
    bool     reported   = false;

    while (true) {
        vTaskDelay(pdMS_TO_TICKS(UI_STALL_POLL_MS));

        uint32_t beat = s_ui_heartbeat.load(std::memory_order_relaxed);
        if (beat != last_beat) {
            last_beat  = beat;
            stalled_ms = 0;
            reported   = false;
            continue;
        }

        stalled_ms += UI_STALL_POLL_MS;
        if (reported || (stalled_ms < UI_STALL_REPORT_MS)) {
            continue;
        }
        reported = true;   /* One dump per stall, not one every poll */

        char *dump = (char *)malloc(UI_STALL_DUMP_BYTES);
        if (dump == nullptr) {
            ESP_UTILS_LOGE("UI stalled %ums, out of memory for a task dump",
                           (unsigned)stalled_ms);
            continue;
        }
        dump[0] = '\0';
        vTaskList(dump);
        ESP_UTILS_LOGE("UI stalled for %u ms; task states below. "
                       "State column: X=running B=blocked R=ready S=suspended D=deleted\n"
                       "Name             State Prio HighWater Num Core\n%s",
                       (unsigned)stalled_ms, dump);
        free(dump);
    }
}

/* Camera self-test. Only bringing the pipeline up actually proves it works. */
static void boot_check_camera(void)
{
#if BOOT_CHECK_CAMERA
    esp_err_t ret = camera_web_server_start_camera();
    s_camera_ok = (ret == ESP_OK);
    if (!s_camera_ok) {
        ESP_UTILS_LOGE("Camera start failed: 0x%x", ret);
    }
#else
    s_camera_ok = true;
#endif
    s_boot_check_done = true;
}

/*==============================================================================
 * I2C 总线恢复，必须在 BSP 第一次碰 I2C 之前执行。
 *
 * 本板屏和 GT911 触摸都没有接复位脚(BSP_LCD_RST / BSP_LCD_TOUCH_RST 均为
 * GPIO_NUM_NC)，只能靠断电复位。一旦固件在 I2C 事务中途被复位(例如触摸读
 * 偶发 NACK 触发看门狗)，从机仍保持 3.3V 供电、停在"等下一个时钟边沿"的
 * 状态把 SDA 一直拉低，之后每次传输都会报 clear bus failed / reset hardware
 * failed，驱动自己永远出不来。
 *
 * 9 个 SCL 脉冲 + 一个 STOP 是标准解锁序列：从机每收到一个脉冲就吐出它卡住
 * 的那个字节的一位，最终释放 SDA。
 *============================================================================*/
static void i2c_bus_recover(void)
{
    constexpr gpio_num_t scl = BSP_I2C_SCL;   // GPIO8
    constexpr gpio_num_t sda = BSP_I2C_SDA;   // GPIO7

    gpio_config_t io = {};
    io.pin_bit_mask = (1ULL << (int)scl) | (1ULL << (int)sda);
    io.mode         = GPIO_MODE_INPUT_OUTPUT_OD;   // 开漏，等效于 I2C 引脚
    io.pull_up_en    = GPIO_PULLUP_ENABLE;
    io.pull_down_en  = GPIO_PULLDOWN_DISABLE;
    io.intr_type     = GPIO_INTR_DISABLE;
    ESP_ERROR_CHECK(gpio_config(&io));

    gpio_set_level(scl, 1);
    gpio_set_level(sda, 1);
    esp_rom_delay_us(20);

    const bool was_stuck = (gpio_get_level(sda) == 0);

    for (int i = 0; i < 9; i++) {
        gpio_set_level(scl, 0);
        esp_rom_delay_us(10);
        gpio_set_level(scl, 1);
        esp_rom_delay_us(10);
    }

    /* STOP: SCL 高电平期间 SDA 由低变高 */
    gpio_set_level(scl, 0);
    esp_rom_delay_us(10);
    gpio_set_level(sda, 0);
    esp_rom_delay_us(10);
    gpio_set_level(scl, 1);
    esp_rom_delay_us(10);
    gpio_set_level(sda, 1);
    esp_rom_delay_us(20);

    const int fin_scl = gpio_get_level(scl);
    const int fin_sda = gpio_get_level(sda);
    ESP_UTILS_LOGW("I2C recovery: SDA before=%s, after SCL=%d SDA=%d %s",
                   was_stuck ? "LOW (slave held the bus)" : "HIGH",
                   fin_scl, fin_sda,
                   (fin_scl && fin_sda) ? "-> bus free"
                                        : "-> STILL STUCK (check pull-ups/wiring)");

    gpio_reset_pin(scl);
    gpio_reset_pin(sda);
}

/* 总线上实际挂了两颗从机：
 *   0x5D  GT911 触摸（INT 为低电平上电时的默认地址）
 *   0x14  同一个 GT911 的另一个可选地址（上电时 INT 为高电平才会用这个）
 *   0x45  DSI 转接板上的背光/电源 MCU，bsp_display_brightness_set() 就是写它
 *
 * GT911 的 RST 和 INT 在这块板子上都是 NC，也就是说它的地址完全由自己的上电
 * 时序决定、外部无法控制。一旦它因为电压跌落等原因重新上电，很可能换到另一个
 * 地址去 —— 那样 0x5D 会永远 NACK，触摸再也回不来，但**芯片其实还活着**。
 * 这个任务就是去分辨这件事，所以除了读电平，还定期扫这三个地址。 */
static void i2c_line_probe_task(void *arg)
{
    (void)arg;
    const gpio_num_t scl = BSP_I2C_SCL;
    const gpio_num_t sda = BSP_I2C_SDA;
    int  streak = 0;                 /* 连续被拉低的采样次数，每 50 ms 采样一次 */
    bool muted  = false;
    int  last_5d = -2, last_14 = -2, last_45 = -2;
    int  tick = 0;

    while (true) {
        vTaskDelay(pdMS_TO_TICKS(50));
        int s = gpio_get_level(scl);
        int d = gpio_get_level(sda);
        tick++;

        /* 正常 I2C 事务期间线本来就会变低 —— 400 kHz 下一个 bit 只有 2.5 µs，
         * 一次采样撞上是完全正常的。所以"单次读到 0"没有任何含义，按"变化即
         * 打印"的写法会把正常通信误报成故障（上一版就是这样，回头看那几条
         * `SCL=0 SDA=1` 全是正常流量）。改成数连续低电平：只有连续 10 次
         * （即 500 ms 一直被拉住）才算真的被钳位。 */
        if (s == 0 || d == 0) {
            streak++;
            if (streak == 10) {
                ESP_UTILS_LOGE("I2C held LOW for 500 ms (SCL=%d SDA=%d): a device is clamping the bus",
                               s, d);
            } else if (streak == 40 && !muted) {
                /* 2 秒都拉不回来：触摸轮询会每 15 ms 刷 3 行错误，先静音，免得
                 * 把串口冲得看不清别的线索 */
                muted = true;
                esp_log_level_set("lcd_panel.io.i2c", ESP_LOG_NONE);
                esp_log_level_set("GT911", ESP_LOG_NONE);
                ESP_UTILS_LOGW("muted lcd_panel.io.i2c / GT911 logs, console stays readable");
            }
        } else if (streak > 0) {
            if (streak >= 10) {
                ESP_UTILS_LOGW("I2C released after %d ms held low", streak * 50);
            }
            streak = 0;
        }

        /* 每 2 秒扫一次地址，只在状态变化时打印，避免刷屏 */
        if ((tick % 40) == 0) {
            i2c_master_bus_handle_t bus = bsp_i2c_get_handle();
            if (bus == nullptr) {
                continue;
            }
            int a5d = (i2c_master_probe(bus, 0x5D, 50) == ESP_OK);
            int a14 = (i2c_master_probe(bus, 0x14, 50) == ESP_OK);
            int a45 = (i2c_master_probe(bus, 0x45, 50) == ESP_OK);

            if (a5d != last_5d || a14 != last_14 || a45 != last_45) {
                ESP_UTILS_LOGW("I2C probe: 0x5D(GT911)=%s 0x14(GT911 alt)=%s 0x45(bkl MCU)=%s",
                               a5d ? "ACK" : "NACK", a14 ? "ACK" : "NACK", a45 ? "ACK" : "NACK");
                last_5d = a5d;
                last_14 = a14;
                last_45 = a45;
            }
        }
    }
}

extern "C" void app_main(void)
{
    ESP_UTILS_LOGI("Display ESP-Brookesia phone demo");

    /* 先解锁 I2C，再让 BSP 初始化触摸和背光 */
    i2c_bus_recover();

    /* 诊断用：只读采样 I2C 两条线的真实电平。
     *
     * gpio_get_level() 不会改动引脚配置(开漏输出的输入通路一直在)，所以对正在
     * 工作的 I2C 没有任何影响。它要回答一个问题：驱动报 bus_busy 的时候，线上
     * 到底是不是真被拉低了？
     *   - 读到 0/0 或 0/1：有器件在持续拉低总线，软件(含 IDF 的硬件清总线)救不
     *     回来，只能靠硬件复位 —— 说明问题在电气层
     *   - 读到 1/1 却仍报 busy：线是好的，是 I2C 外设状态机卡住，可以靠
     *     deinit + reinit 自愈 */
    xTaskCreate(i2c_line_probe_task, "i2c_probe", 3072, nullptr, 1, nullptr);


    {
        const char *rr;
        switch (esp_reset_reason()) {
        case ESP_RST_POWERON:   rr = "POWERON (power lost or EN toggled)"; break;
        case ESP_RST_BROWNOUT:  rr = "BROWNOUT (supply dipped)"; break;
        case ESP_RST_PANIC:     rr = "PANIC (software crash)"; break;
        case ESP_RST_INT_WDT:   rr = "INT_WDT"; break;
        case ESP_RST_TASK_WDT:  rr = "TASK_WDT"; break;
        case ESP_RST_WDT:       rr = "WDT (other)"; break;
        case ESP_RST_SW:        rr = "SW (esp_restart)"; break;
        default:                rr = "OTHER"; break;
        }
        ESP_UTILS_LOGW("Last reset reason: %s", rr);
    }

    /* Runs in its own task so the LED keeps cycling however slow display init
     * is, including the case where it hangs and never returns. */
    xTaskCreate(boot_led_task, "boot_led", 3072, nullptr, 5, nullptr);

    /* NOTE: the network thread used to be started HERE, before the display came
     * up. That made esp_hosted's SDIO init and the Wi-Fi driver race against the
     * BSP's I2C/DSI bring-up, and on this board it showed up as
     *   "i2c.master: clear bus failed" x3  right before the panel init,
     * followed by main hanging in mipi_dsi_host_ll_gen_is_read_cmd_busy.
     * The standalone lvgl_demo_v9 (same BSP, same pins, 400kHz, no Wi-Fi)
     * starts fine, which points at the concurrency rather than the hardware.
     * Display now goes first; the network follows in the background. */
/*
If you need to use the three-cache anti-tear configuration, you need to fix idf 5.5. Refer to: https://github.com/espressif/esp-iot-solution/blob/da973d162cc88736a4e05e6582393e666f221c2a/components/display/tools/esp_lvgl_adapter/README.md?plain=1#L671-L709
*/

    bsp_display_cfg_t cfg = {
        .lv_adapter_cfg = ESP_LV_ADAPTER_DEFAULT_CONFIG(),
        .rotation = (esp_lv_adapter_rotation_t)EXAMPLE_DISPLAY_ROTATION_DEG,
        .tear_avoid_mode = EXAMPLE_TEAR_AVOID_MODE,
        .touch_flags = {
            .swap_xy = EXAMPLE_TOUCH_SWAP_XY,
            .mirror_x = EXAMPLE_TOUCH_MIRROR_X,
            .mirror_y = EXAMPLE_TOUCH_MIRROR_Y}};

    /* A dead display is not fatal here: app_main carries on and the RGB LED is
     * what reports the failure. */
    s_display_ok = (bsp_display_start_with_config(&cfg) != nullptr);
    if (s_display_ok) {
        /* The local camera preview writes straight into the panel frame buffer,
         * bypassing the rotation the adapter applies to LVGL's output, so it has
         * to be told the angle to turn frames by itself. */
        camera_local_preview_set_rotation(EXAMPLE_DISPLAY_ROTATION_DEG);

        esp_err_t ret = bsp_display_brightness_set(EXAMPLE_DISPLAY_BRIGHTNESS_PERCENT);
        if (ret != ESP_OK) {
            ESP_UTILS_LOGE("Set display brightness(%d%%) failed: %s",
                           EXAMPLE_DISPLAY_BRIGHTNESS_PERCENT, esp_err_to_name(ret));
        }

        /* Configure GUI lock */
        LvLock::registerCallbacks([](int timeout_ms)
                                  {
            esp_err_t ret = bsp_display_lock(timeout_ms);
            ESP_UTILS_CHECK_FALSE_RETURN(ret == ESP_OK, false, "Lock failed (timeout_ms: %d)", timeout_ms);

            return true; }, []()
                                  {
            bsp_display_unlock();
            return true; });
    } else {
        ESP_UTILS_LOGE("Start display failed, skip UI and keep blinking RGB LED");
    }

    /* Display is up (or has definitively failed) before any networking starts,
     * so esp_hosted's SDIO bring-up can no longer interleave with the panel's
     * I2C/DSI initialisation. */
    {
        esp_utils::thread_config_guard thread_config({
            .name = "cam_web",
            .stack_size = 10240,
        });
        boost::thread([]()
                      {
#if DIAG_NET_START_DELAY_MS > 0
            ESP_UTILS_LOGW("DIAG: network start delayed by %d ms, touch should stay healthy until then",
                           DIAG_NET_START_DELAY_MS);
            vTaskDelay(pdMS_TO_TICKS(DIAG_NET_START_DELAY_MS));
            ESP_UTILS_LOGW("DIAG: network start begins now, watch the I2C errors from here");
#endif
            esp_err_t ret = camera_web_server_start();
            s_wifi_ok = (ret == ESP_OK);
            if (!s_wifi_ok) {
                ESP_UTILS_LOGE("WiFi/network start failed: 0x%x", ret);
            }
            s_net_check_done = true; })
            .detach();
    }

    /* Mirror the LED on screen while waiting for the network verdict, which the
     * camera app depends on. */
    boot_screen_follow_led();
    /* 这里取的只是"临时结论"：esp_hosted 建链 + 关联 + DHCP 通常要 12~20 s，
     * 而等待窗口只有 10 s，所以此刻 state 往往还是 WIFI_CONNECTING。真正的结论
     * 由下面 net_verdict 任务在稍后补打一行，别把这一行当成最终判定。 */
    ESP_UTILS_LOGI("Network verdict (provisional, may still be associating): wifi_ok=%d (state=%d)",
                   (int)s_wifi_ok, (int)camera_web_server_get_state());

    if (!s_display_ok) {
        /* No display means no UI: finish the camera self-test and leave the
         * boot_led task cycling to report the failure. */
        boot_check_camera();
        ESP_UTILS_LOGE("Boot self-test FAILED: display=0 wifi=%d camera=%d",
                       (int)s_wifi_ok, (int)s_camera_ok);
        return;
    }

    boot_screen_fill(0x000000);

    /* Create a phone object */
    Phone *phone = new (std::nothrow) Phone();
    ESP_UTILS_CHECK_NULL_EXIT(phone, "Create phone failed");

    /* Try using a stylesheet that corresponds to the resolution */
    ESP_UTILS_LOGI("LCD %dx%d, rotate %d deg -> UI %dx%d (touch swap=%d mirror=%d/%d)",
                   (int)BSP_LCD_H_RES, (int)BSP_LCD_V_RES, EXAMPLE_DISPLAY_ROTATION_DEG,
                   (int)EXAMPLE_UI_H_RES, (int)EXAMPLE_UI_V_RES,
                   EXAMPLE_TOUCH_SWAP_XY, EXAMPLE_TOUCH_MIRROR_X, EXAMPLE_TOUCH_MIRROR_Y);

    Stylesheet *stylesheet = nullptr;
#ifdef EXAMPLE_PHONE_STYLESHEET
    stylesheet = new (std::nothrow) Stylesheet(EXAMPLE_PHONE_STYLESHEET);
    ESP_UTILS_CHECK_NULL_EXIT(stylesheet, "Create stylesheet failed");
#else
    ESP_UTILS_LOGW("No stylesheet matches %dx%d, fall back to the built-in default",
                   (int)EXAMPLE_UI_H_RES, (int)EXAMPLE_UI_V_RES);
#endif
    if (stylesheet)
    {
        ESP_UTILS_LOGI("Using stylesheet (%s)", stylesheet->core.name);
        ESP_UTILS_CHECK_FALSE_EXIT(phone->addStylesheet(stylesheet), "Add stylesheet failed");
        ESP_UTILS_CHECK_FALSE_EXIT(phone->activateStylesheet(stylesheet), "Activate stylesheet failed");
        delete stylesheet;
    }

    {
        // When operating on non-GUI tasks, should acquire a lock before operating on LVGL
        LvLockGuard gui_guard;

        /* Begin the phone */
        ESP_UTILS_CHECK_FALSE_EXIT(phone->begin(), "Begin failed");
        // assert(phone->getDisplay().showContainerBorder() && "Show container border failed");

        /* Init and install apps from registry */
        std::vector<systems::base::Manager::RegistryAppInfo> inited_apps;
        ESP_UTILS_CHECK_FALSE_EXIT(phone->initAppFromRegistry(inited_apps), "Init app registry failed");
        ESP_UTILS_CHECK_FALSE_EXIT(phone->installAppFromRegistry(inited_apps), "Install app registry failed");

        /* Create a timer to update the clock */
        lv_timer_create([](lv_timer_t *t)
                        {
            time_t now;
            struct tm timeinfo;
            Phone *phone = (Phone *)t->user_data;

            ESP_UTILS_CHECK_NULL_EXIT(phone, "Invalid phone");

            time(&now);
            localtime_r(&now, &timeinfo);

            ESP_UTILS_CHECK_FALSE_EXIT(
                phone->getDisplay().getStatusBar()->setClock(timeinfo.tm_hour, timeinfo.tm_min),
                "Refresh status bar failed"
            ); }, 1000, phone);

        /* Heartbeat for the stall detector. Stops as soon as the LVGL task
         * stops running timers, which is exactly the condition of interest. */
        lv_timer_create([](lv_timer_t *t)
                        {
            (void)t;
            s_ui_heartbeat.fetch_add(1, std::memory_order_relaxed); }, 100, nullptr);
    }

    xTaskCreate(ui_stall_monitor_task, "ui_stall", 4096, nullptr, 1, nullptr);

    /* Camera self-test runs last, after the launcher is up. The camera SCCB bus
     * and the touch controller share one I2C bus (GPIO7/8), so this must not run
     * concurrently with bsp_display_start_with_config(). */
    boot_check_camera();

    if (boot_self_test_passed()) {
        ESP_UTILS_LOGI("Boot self-test OK: display=1 wifi=1 camera=1");
    } else if (!s_wifi_ok && (camera_web_server_get_state() == CAM_WEB_STATE_WIFI_CONNECTING ||
                              camera_web_server_get_state() == CAM_WEB_STATE_IDLE)) {
        /* 不是真的失败：只是结论下得太早（见上面 provisional 那行）。 */
        ESP_UTILS_LOGW("Boot self-test pending: display=%d camera=%d, wifi still associating",
                       (int)s_display_ok, (int)s_camera_ok);
    } else {
        ESP_UTILS_LOGE("Boot self-test FAILED: display=%d wifi=%d camera=%d (RGB LED keeps cycling)",
                       (int)s_display_ok, (int)s_wifi_ok, (int)s_camera_ok);
    }

    /* 等网络真正的结论出来再打一行，这样"Wi-Fi 到底通没通"不会被启动窗口
     * 截断成假失败。最多等 60 s，超时也如实报告。 */
    xTaskCreate([](void *) {
        for (int i = 0; i < 600 && !s_net_check_done; i++) {
            vTaskDelay(pdMS_TO_TICKS(100));
        }
        ESP_UTILS_LOGI("Network verdict (final): wifi_ok=%d state=%d", (int)s_wifi_ok,
                       (int)camera_web_server_get_state());
        /* 任务函数绝不能 return：本工程 CONFIG_FREERTOS_TASK_FUNCTION_WRAPPER=n
         * （因为 OPTIMIZATION_PERF=y 且 COREDUMP_ENABLE_TO_NONE=y），
         * 返回时会 ret 到 ra=0 -> Instruction access fault @ MEPC=0x0 并复位。 */
        vTaskDelete(nullptr); },
                "net_verdict", 3072, nullptr, 1, nullptr);

    if constexpr (EXAMPLE_SHOW_MEM_INFO)
    {
        esp_utils::thread_config_guard thread_config({
            .name = "mem_info",
            .stack_size = 4096,
        });
        boost::thread([=]()
                      {
            char buffer[128];    /* Make sure buffer is enough for `sprintf` */
            size_t internal_free = 0;
            size_t internal_total = 0;
            size_t external_free = 0;
            size_t external_total = 0;

            while (1) {
                internal_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
                internal_total = heap_caps_get_total_size(MALLOC_CAP_INTERNAL);
                external_free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
                external_total = heap_caps_get_total_size(MALLOC_CAP_SPIRAM);
                sprintf(buffer,
                        "\t           Biggest /     Free /    Total\n"
                        "\t  SRAM : [%8d / %8d / %8d]\n"
                        "\t PSRAM : [%8d / %8d / %8d]",
                        heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL), internal_free, internal_total,
                        heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM), external_free, external_total);
                ESP_UTILS_LOGI("\n%s", buffer);

                {
                    LvLockGuard gui_guard;
                    ESP_UTILS_CHECK_FALSE_EXIT(
                        phone->getDisplay().getRecentsScreen()->setMemoryLabel(
                            internal_free / 1024, internal_total / 1024, external_free / 1024, external_total / 1024
                        ), "Set memory label failed"
                    );
                }

                boost::this_thread::sleep_for(boost::chrono::seconds(5));
            } })
            .detach();
    }
}

/*
  GPIO Sweep —— ESP32-P4 全 GPIO 依次输出高/低电平

  依次把排针上引出的每一个"可用"的引脚配置为输出，
  先输出高电平，再输出低电平，然后释放（回到输入态）并切换到下一个引脚，
  一轮扫完后暂停片刻再从头开始。

  跳过的引脚分三类：
    1. 芯片判定为不能做输出的（GPIO_IS_VALID_OUTPUT_GPIO）
    2. 已被系统占用的（Flash / PSRAM / USB 等，esp_gpio_is_reserved）
    3. 用户自定义 SKIP_PINS[]（串口引脚、BOOT strapping 脚等）

  ⚠️ 注意：把引脚强行拉成输出前，请确认该引脚外部没有接"别的芯片的输出"
     （比如按键直接接 3V3、传感器的输出脚、电源使能脚等），否则可能对拉烧毁引脚。
     板子上有专门用途的引脚请加进下面的 SKIP_PINS[] 里。

  Board: ESP32-P4-Mini —— 排针 P1/P2/P3 共引出 53 个 GPIO
         (GPIO0~GPIO23 + GPIO26~GPIO54；GPIO24/25 走了 USB D-/D+，未引出)
*/

#include "driver/gpio.h"     // GPIO_IS_VALID_OUTPUT_GPIO, gpio_hold_dis
#include "driver/rtc_io.h"   // rtc_gpio_deinit —— GPIO0~15 是 RTC/LP 引脚
#include "soc/soc_caps.h"  // SOC_GPIO_PIN_COUNT

#include "esp_ldo_regulator.h"  // 片内 LDO，用于给 SDMMC IO 电源轨供电

#if __has_include(<esp_private/esp_gpio_reserve.h>)
#include <esp_private/esp_gpio_reserve.h>
#define HAS_GPIO_RESERVE_API 1
#endif

// ======================= 可调参数 =======================

// GPIO39~48 是 SDMMC Slot0 的专用 IO，它们的 IO 电源轨独立于主 3V3
// (soc_caps.h: SOC_SDMMC_IO_POWER_EXTERNAL)，乐鑫参考设计由片内 LDO_VO4 供电。
// 不打开这路 LDO，这 10 个脚就是"没电"的，写高低电平也驱动不出来。
// 单脚排查模式：设成 >=0 的引脚号，就只对这一个脚反复闪，方便万用表/LED 定点测。
// 设成 -1 则正常轮流扫描全部引脚。
#define FOCUS_PIN -1

#define RUN_DIAGNOSTICS 1       // 启动时先做一次引脚回读自检
#define ENABLE_SD_IO_LDO 1      // 置 0 可关掉（此时 GPIO39~48 大概率无输出）
#define SD_IO_LDO_CHANNEL 4     // LDO_VO4
#define SD_IO_LDO_VOLTAGE_MV 3300

static const uint32_t HIGH_MS = 300;  // 每个引脚高电平持续时间 (ms)
static const uint32_t LOW_MS = 300;   // 每个引脚低电平持续时间 (ms)
static const uint32_t GAP_MS = 100;   // 引脚之间的间隔 (ms)
static const uint32_t ROUND_MS = 100;  // 每扫完一轮后的停顿 (ms)

// ESP32-P4-Mini 排针实际引出的 GPIO（依据板子原理图 P1 / P2 / P3）
// 共 53 个：GPIO0~GPIO23 + GPIO26~GPIO54，按编号从小到大依次扫描
// GPIO24 / GPIO25 未以 GPIO 形式引出（走了 P3 的 USBD_N / USBD_P）
static const int BOARD_GPIOS[] = {
  0,  1,  2,  3,  4,  5,  6,  7,  8,  9,
  10, 11, 12, 13, 14, 15, 16, 17, 18, 19,
  20, 21, 22, 23,
  /* 24, 25 未引出（USBD_N / USBD_P） */
  26, 27, 28, 29,
  30, 31, 32, 33, 34, 35, 36, 37, 38, 39,
  40, 41, 42, 43, 44, 45, 46, 47, 48, 49,
  50, 51, 52, 53, 54,
};

// 测试完是否把引脚释放回输入态（true = 同一时刻只有一个引脚被驱动，更安全）
static const bool RELEASE_AFTER_TEST = true;

// 需要跳过的引脚：串口、板载外设、以及任何你不想被拉动的脚
static const int SKIP_PINS[] = {
  // TX,  // GPIO37 — UART0 TX（串口打印用，拉动会导致乱码）
  // RX,  // GPIO38 — UART0 RX
  35,  // BOOT_MODE  — 启动 strapping 脚，拉低会影响下次复位启动
  36,  // BOOT_MODE2 — 同上（带上拉）
};

// ======================= 内部实现 =======================

static uint8_t pinList[SOC_GPIO_PIN_COUNT];  // 实际要扫描的引脚
static int pinCount = 0;
static int cursor = 0;      // 当前扫到第几个
static uint32_t roundNo = 0;  // 第几轮

static bool isSkipped(int pin) {
  for (size_t i = 0; i < sizeof(SKIP_PINS) / sizeof(SKIP_PINS[0]); i++) {
    if (SKIP_PINS[i] == pin) {
      return true;
    }
  }
  return false;
}

static bool isReserved(int pin) {
#ifdef HAS_GPIO_RESERVE_API
  return esp_gpio_is_reserved(BIT64(pin));
#else
  (void)pin;
  return false;
#endif
}

// 扫描一遍所有引脚，挑出可以安全驱动的，存进 pinList[]
static void buildPinList() {
  pinCount = 0;
  Serial.println();
  Serial.printf("检查排针上引出的 %d 个 GPIO：\n", (int)(sizeof(BOARD_GPIOS) / sizeof(BOARD_GPIOS[0])));

  for (size_t idx = 0; idx < sizeof(BOARD_GPIOS) / sizeof(BOARD_GPIOS[0]); idx++) {
    const int pin = BOARD_GPIOS[idx];
    const char *reason = nullptr;

    if (!GPIO_IS_VALID_OUTPUT_GPIO(pin)) {
      reason = "不支持输出";
    } else if (isReserved(pin)) {
      reason = "已被系统占用 (Flash/PSRAM/USB...)";
    } else if (isSkipped(pin)) {
      reason = "在 SKIP_PINS 列表中";
    }

    if (reason != nullptr) {
      Serial.printf("  GPIO%-2d  跳过 —— %s\n", pin, reason);
      continue;
    }
    pinList[pinCount++] = (uint8_t)pin;
  }

  Serial.printf("\n共 %d 个引脚参与轮询：", pinCount);
  for (int i = 0; i < pinCount; i++) {
    Serial.printf("%d%s", pinList[i], (i + 1 < pinCount) ? ", " : "\n");
  }
  Serial.println();
}

// 驱动前先把引脚从"非普通 GPIO"的状态里拉回来：
//  - gpio_hold_dis(): 解除可能残留的 pad hold（深睡/复位后可能还锁着）
//  - rtc_gpio_deinit(): GPIO0~15 是 P4 的 RTC/LP 引脚，有独立的 RTC IOMUX。
//    只要 pad 还挂在 LP_IO 通路上，HP 侧的 digitalWrite 就到不了引脚。
static void preparePin(int pin) {
  gpio_hold_dis((gpio_num_t)pin);
  if (rtc_gpio_is_valid_gpio((gpio_num_t)pin)) {
    rtc_gpio_deinit((gpio_num_t)pin);
  }
}

// 对单个引脚做一次 高 -> 低 的输出
static void pulsePin(uint8_t pin) {
  preparePin(pin);
  pinMode(pin, OUTPUT);

  digitalWrite(pin, HIGH);
  Serial.printf("GPIO%-2d  HIGH\n", pin);
  delay(HIGH_MS);

  digitalWrite(pin, LOW);
  Serial.printf("GPIO%-2d  LOW\n", pin);
  delay(LOW_MS);

  if (RELEASE_AFTER_TEST) {
    pinMode(pin, INPUT);  // 释放，恢复高阻态
  }
}

// 打开 SDMMC IO 电源轨，让 GPIO39~48 能真正驱动
static void enableSdIoPower() {
#if ENABLE_SD_IO_LDO
  static esp_ldo_channel_handle_t ldoHandle = NULL;
  esp_ldo_channel_config_t cfg = {};
  cfg.chan_id = SD_IO_LDO_CHANNEL;
  cfg.voltage_mv = SD_IO_LDO_VOLTAGE_MV;

  esp_err_t err = esp_ldo_acquire_channel(&cfg, &ldoHandle);
  if (err == ESP_OK) {
    Serial.printf("LDO_VO%d 已开启 @ %d mV -> GPIO39~48 供电正常\n",
                  SD_IO_LDO_CHANNEL, SD_IO_LDO_VOLTAGE_MV);
  } else {
    Serial.printf("LDO_VO%d 开启失败: %s（GPIO39~48 可能无输出）\n",
                  SD_IO_LDO_CHANNEL, esp_err_to_name(err));
  }
#endif
}

// ---------------------- 引脚自检 ----------------------
// OUTPUT 在 arduino-esp32 里是 0x03（含 INPUT 位），输出时输入通路仍开着，
// 所以 digitalRead() 读到的是引脚上的真实电平，可以回读验证 pad 到底通不通电。
#if RUN_DIAGNOSTICS
// 待自检的引脚：SDMMC 那一段 + 一个已知正常的脚做对照
// 自检覆盖 BOARD_GPIOS 里的全部引脚，一次打完不用手挑

static void diagOnePin(int pin) {
  preparePin(pin);
  pinMode(pin, OUTPUT);
  digitalWrite(pin, HIGH);
  delayMicroseconds(200);
  int rdHigh = digitalRead(pin);

  digitalWrite(pin, LOW);
  delayMicroseconds(200);
  int rdLow = digitalRead(pin);

  pinMode(pin, INPUT_PULLUP);
  delayMicroseconds(500);
  int rdPullup = digitalRead(pin);
  pinMode(pin, INPUT);

  const char *verdict;
  if (rdHigh == 1 && rdLow == 0) {
    verdict = "正常 —— 引脚能驱动，LED 不亮请查接线/限流电阻/极性";
  } else if (rdHigh == 0 && rdLow == 0 && rdPullup == 0) {
    verdict = "死的 —— pad 无 IO 供电，或被外部强拉到 GND";
  } else if (rdHigh == 1 && rdLow == 1) {
    verdict = "被外部拉高 —— 拉不下来，查是否短接到 3V3";
  } else {
    verdict = "异常 —— 读数不自洽";
  }
  Serial.printf("  GPIO%-2d  推高=%d  推低=%d  上拉=%d   %s\n", pin, rdHigh, rdLow, rdPullup, verdict);
}

static void runDiagnostics() {
  Serial.println("\n---- 引脚回读自检 ----");
  Serial.println("  (推高应为 1、推低应为 0、上拉应为 1)");
  for (size_t i = 0; i < sizeof(BOARD_GPIOS) / sizeof(BOARD_GPIOS[0]); i++) {
    diagOnePin(BOARD_GPIOS[i]);
  }
  Serial.println("----------------------\n");
}
#else
static void runDiagnostics() {}
#endif

void setup() {
  Serial.begin(115200);
  delay(500);  // 等串口就绪，避免开头的日志丢失

  Serial.println("\n===== ESP32-P4 GPIO Sweep =====");
  enableSdIoPower();  // 必须在自检和扫描之前打开 SDMMC IO 电源轨
  runDiagnostics();
  buildPinList();

  if (pinCount == 0) {
    Serial.println("没有可用的引脚，请检查 SKIP_PINS 配置。");
  }
}

void loop() {
#if FOCUS_PIN >= 0
  pulsePin(FOCUS_PIN);
  delay(GAP_MS);
  return;
#endif

  if (pinCount == 0) {
    delay(1000);
    return;
  }

  if (cursor == 0) {
    Serial.printf("---- 第 %lu 轮 ----\n", (unsigned long)(++roundNo));
  }

  pulsePin(pinList[cursor]);

  cursor++;
  if (cursor >= pinCount) {
    cursor = 0;
    delay(ROUND_MS);
  } else {
    delay(GAP_MS);
  }
}

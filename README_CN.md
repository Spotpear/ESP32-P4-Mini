# ESP32-P4-Mini 开发板

[English Version](./README.md)

本仓库包含 **ESP32-P4-Mini** 开发板及其配套开发套件的示例程序和固件。

## 概述

ESP32-P4-Mini 是一款基于乐鑫 ESP32-P4 系列芯片的强大开发板，具有以下特性：
- 32MB PSRAM
- 32MB Flash
- 支持 OV5647 摄像头
- 兼容 4.3 英寸（480x800）和 10.1 英寸（800x1280）LCD 显示屏

## 仓库结构

```
ESP32-P4-Mini/
├── examples/
│   ├── arduino/           # Arduino 示例程序
│   │   └── GPIOTEST/      # GPIO 测试示例
│   └── ESP-IDF/           # ESP-IDF 示例程序
│       ├── Displaycolorbar/        # 显示彩条测试
│       ├── HelloWorld/             # Hello World 示例
│       ├── i2c_tools/              # I2C 工具
│       ├── lvgl_demo_v9/           # LVGL v9 演示
│       ├── simple_video_server/    # 简单视频流服务器
│       ├── wifistation/            # WiFi 站点示例
│       └── esp_brookesia_phone/    # ESP-Brookesia Phone UI 演示
└── firmware/             # 预编译固件
```

## 快速入门

### 硬件要求

- ESP32-P4-Mini 开发板
- 可选：OV5647 摄像头模块
- 可选：LCD 显示屏（4.3 英寸 480x800 或 10.1 英寸 800x1280）

### ESP-IDF 要求

- 本项目支持 IDF release/v5.3 及更高版本
- 请按照 [ESP-IDF 编程指南](https://docs.espressif.com/projects/esp-idf/zh_CN/latest/esp32/get-started/index.html) 设置开发环境

### Arduino 支持

Arduino 示例程序使用方法：
1. 安装 Arduino IDE
2. 安装 ESP32 开发板支持
3. 选择适合 ESP32-P4 的开发板配置

## 示例说明

### ESP-IDF 示例

| 示例 | 说明 |
|------|------|
| **Displaycolorbar** | LCD 显示彩条测试 |
| **HelloWorld** | ESP32-P4 基础示例 |
| **i2c_tools** | I2C 总线扫描和设备检测工具 |
| **lvgl_demo_v9** | LVGL v9 图形库演示 |
| **simple_video_server** | WiFi 视频流服务器（含 Web 界面）|
| **wifistation** | WiFi 站点模式及各种连接示例 |
| **esp_brookesia_phone** | ESP-Brookesia Phone UI 系统演示（支持 480x800 和 1024x600 分辨率）|

### Arduino 示例

| 示例 | 说明 |
|------|------|
| **GPIOTEST/Blink** | Arduino 基础 GPIO 闪烁测试 |

## 编译与烧录

### 使用 ESP-IDF

编译并烧录项目（将 `PORT` 替换为您的串口）：

```bash
idf.py -p PORT flash monitor
```

退出串口监视器：按 `Ctrl+]`

### 使用 Arduino IDE

1. 在 Arduino IDE 中打开 `.ino` 文件
2. 选择正确的开发板和端口
3. 点击"上传"

## 固件

预编译固件位于 `firmware/` 目录：
- `ESP32-P4-Mini-factory.bin` - 出厂固件
- `ESP32-P4-Mini-factory-4.3横屏.bin` - 4.3 英寸横屏出厂固件
- `ESP32-P4-Mini-factory-4.3竖屏.bin` - 4.3 英寸竖屏出厂固件
- `ESP32-P4-Mini-GPIOTEST.bin` - GPIO 测试固件
- `ESP32-P4-EXT.bin` - 扩展功能固件
- `video_lcd_display.bin` - 视频显示固件

## 文档

- [ESP-IDF 编程指南](https://docs.espressif.com/projects/esp-idf/zh_CN/latest/)
- [ESP32-P4 技术参考手册](https://docs.espressif.com/projects/esp-idf/zh_CN/latest/esp32p4/)

## 技术支持

如有技术问题，请通过以下渠道获取支持：
- 访问 [esp32.com 论坛](https://esp32.com/)
- 查看 [ESP32-P4 文档](https://docs.espressif.com/projects/esp-idf/zh_CN/latest/esp32p4/)
- 在本仓库提交 Issue

## 许可证

各示例程序的许可证信息请参阅相应的示例目录。

## 购买渠道

ESP32-P4-Mini 开发板及配件可从以下渠道购买：
- [斑梨电子 Spotpear](https://spotpear.cn/shop/ESP32P4-C6-MINI-32MB-PSRAM-32MB-Flash-OV5647-4.3inch-480x800-10.1inch-800x1280/ESP32-P4-MINI-A.html)

---

**注意**：这是 ESP32-P4-Mini 示例程序和固件的非官方仓库。官方乐鑫文档和工具请访问 [docs.espressif.com](https://docs.espressif.com/)。

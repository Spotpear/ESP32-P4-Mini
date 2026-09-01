# ESP32-P4-Mini Development Board

[中文版](./README_CN.md)

This repository contains example programs and firmware for the **ESP32-P4-Mini** development board and its companion development kit.

## Overview

The ESP32-P4-Mini is a powerful development board based on Espressif's ESP32-P4 series chip, featuring:
- 32MB PSRAM
- 32MB Flash
- Support for OV5647 camera
- Compatible with 4.3-inch (480x800) and 10.1-inch (800x1280) LCD displays

## Repository Structure

```
ESP32-P4-Mini/
├── examples/
│   ├── arduino/           # Arduino examples
│   │   └── GPIOTEST/      # GPIO test example
│   └── ESP-IDF/           # ESP-IDF examples
│       ├── Displaycolorbar/        # Display color bar test
│       ├── HelloWorld/             # Hello World example
│       ├── i2c_tools/              # I2C tools utility
│       ├── lvgl_demo_v9/           # LVGL v9 demo
│       ├── simple_video_server/    # Simple video streaming server
│       ├── wifistation/            # WiFi station examples
│       └── esp_brookesia_phone/    # ESP-Brookesia Phone UI demo
└── firmware/             # Pre-built firmware binaries
```

## Getting Started

### Hardware Requirements

- ESP32-P4-Mini development board
- Optional: OV5647 camera module
- Optional: LCD display (4.3-inch 480x800 or 10.1-inch 800x1280)

### ESP-IDF Requirements

- This project supports IDF release/v5.3 and later
- Follow the [ESP-IDF Programming Guide](https://docs.espressif.com/projects/esp-idf/en/latest/esp32/get-started/index.html) to set up your development environment

### Arduino Support

For Arduino examples:
1. Install Arduino IDE
2. Install ESP32 board support
3. Select the appropriate board configuration for ESP32-P4

## Example Descriptions

### ESP-IDF Examples

| Example | Description |
|---------|-------------|
| **Displaycolorbar** | Test LCD display with color bars |
| **HelloWorld** | Basic "Hello World" example for ESP32-P4 |
| **i2c_tools** | I2C bus scanning and device detection utility |
| **lvgl_demo_v9** | LVGL v9 graphics library demonstration |
| **simple_video_server** | WiFi video streaming server with web interface |
| **wifistation** | WiFi station mode with various connectivity examples |
| **esp_brookesia_phone** | ESP-Brookesia Phone UI system demo (supports 480x800 and 1024x600 resolutions) |

### Arduino Examples

| Example | Description |
|---------|-------------|
| **GPIOTEST/Blink** | Basic GPIO blink test for Arduino |

## Building and Flashing

### Using ESP-IDF

Build and flash the project (replace `PORT` with your serial port):

```bash
idf.py -p PORT flash monitor
```

To exit the serial monitor, press `Ctrl+]`.

### Using Arduino IDE

1. Open the `.ino` file in Arduino IDE
2. Select the correct board and port
3. Click "Upload"

## Firmware

Pre-built firmware binaries are available in the `firmware/` directory:
- `ESP32-P4-Mini-factory.bin` - Factory firmware
- `ESP32-P4-Mini-factory-4.3横屏.bin` - Factory firmware for 4.3" landscape display
- `ESP32-P4-Mini-factory-4.3竖屏.bin` - Factory firmware for 4.3" portrait display
- `ESP32-P4-Mini-GPIOTEST.bin` - GPIO test firmware
- `ESP32-P4-EXT.bin` - Extended functionality firmware
- `video_lcd_display.bin` - Video display firmware

## Documentation

- [ESP-IDF Programming Guide](https://docs.espressif.com/projects/esp-idf/en/latest/)
- [ESP32-P4 Technical Reference Manual](https://docs.espressif.com/projects/esp-idf/en/latest/esp32p4/)

## Technical Support

For technical questions and support:
- Visit [esp32.com forum](https://esp32.com/)
- Check [ESP32-P4 documentation](https://docs.espressif.com/projects/esp-idf/en/latest/esp32p4/)
- Submit issues on this repository

## License

Please refer to individual example directories for license information.

## Purchase

The ESP32-P4-Mini development board and accessories can be purchased from:
- [Spotpear (斑梨电子)](https://spotpear.cn/shop/ESP32P4-C6-MINI-32MB-PSRAM-32MB-Flash-OV5647-4.3inch-480x800-10.1inch-800x1280/ESP32-P4-MINI-A.html)

---

**Note**: This is an unofficial repository for ESP32-P4-Mini examples and firmware. For official Espressif documentation and tools, please visit [docs.espressif.com](https://docs.espressif.com/).

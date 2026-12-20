# Toolchain

- PlatformIO in VS Code, C++17, Unity for host tests.
- Environments: `esp32c6` (firmware) and `native` (host tests for `lib/starmeteo/`).

## ESP32-C6 platform

The C6 needs Arduino-ESP32 core **3.x** (ESP-IDF 5.x). The official `espressif32` platform does
not ship it, and the stock board definitions reject `framework = arduino`. Use the community
**pioarduino** fork:

```ini
[env:esp32c6]
platform = https://github.com/pioarduino/platform-espressif32/releases/download/54.03.20/platform-espressif32.zip
board = esp32-c6-devkitc-1          ; or -devkitm-1, match the actual board
framework = arduino
monitor_speed = 115200
build_flags =
    -D ARDUINO_USB_MODE=1
    -D ARDUINO_USB_CDC_ON_BOOT=1

[env:native]
platform = native
test_framework = unity
```

- Check for a newer pioarduino release tag before pinning.
- Core 3.x breaks compatibility with 2.x. Snippets ported from 2.x code may need Espressif's
  2.x→3.0 migration guide.

## Radio library

- Use **RadioLib**. It is maintained, supports the C6, and provides `PagerClient`. RadioHead
  (`RH_RF69`, used by CelebWeather) predates the C6 and may need RISC-V patches.
- CelebWeather's [`src/radio.cpp`](https://github.com/obones/CelebWeather/blob/main/src/radio.cpp)
  is the authoritative source of RFM69 **register values**, not code to port as-is.
- Target radio config: packet mode, fixed length 0 (unlimited), sync word off, preamble 0, FSK
  with no shaping, deviation 4500 Hz, 1200 bps, TX power at minimum.

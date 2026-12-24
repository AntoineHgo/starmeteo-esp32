# Toolchain

- PlatformIO in VS Code, C++17, Unity for host tests.
- Environments, see `platformio.ini`:
  - `native`: library tests. No RadioLib here, so `lib/starmeteo/` can't depend on it by accident.
  - `native_radiolib`: POCSAG cross-check against RadioLib.
  - `esp32c6`: firmware, to be added in milestone 3 with the settings below.
- `pio test` runs both host environments. Don't run them as two parallel `pio` commands: they
  share `.pio/build`, and one may try to clean it under the other.
- `tools/golden/generate.sh` regenerates `test/test_golden/golden_vectors.h` from CelebWeather's
  unmodified encoder (downloaded at a pinned commit, checksums verified).

## ESP32-C6 platform

The C6 needs Arduino-ESP32 core **3.x** (ESP-IDF 5.x). The official `espressif32` platform does
not ship it, and the stock board definitions reject `framework = arduino`. Use the community
**pioarduino** fork:

```ini
[env:esp32c6]
platform = https://github.com/pioarduino/platform-espressif32/releases/download/55.03.313/platform-espressif32.zip
board = esp32-c6-devkitc-1
lib_deps = jgromes/RadioLib@8.0.0
framework = arduino
monitor_speed = 115200
build_flags =
    -D ARDUINO_USB_MODE=1
    -D ARDUINO_USB_CDC_ON_BOOT=1
```

- Checked 2026-12-20: latest is `61.04.00` (Arduino core **4.0**, ESP-IDF 6.1, a new major
  released 2026-11-19). The latest 3.x is `55.03.313` (core 3.3.13, ESP-IDF 5.5.6). Decided:
  pin `55.03.313` and revisit 4.x once it has had a few patch releases.
- RadioLib: pin `jgromes/RadioLib@8.0.0` (latest, 2026-11-07).
- `pio` lives at `~/.platformio/penv/bin/pio` and is not on `PATH`.
- Core 3.x breaks compatibility with 2.x. Snippets ported from 2.x code may need Espressif's
  2.x→3.0 migration guide.

## Radio library

- Use **RadioLib**. It is maintained, supports the C6, and provides `PagerClient`. RadioHead
  (`RH_RF69`, used by CelebWeather) predates the C6 and may need RISC-V patches.
- CelebWeather's [`src/radio.cpp`](https://github.com/obones/CelebWeather/blob/main/src/radio.cpp)
  is the authoritative source of RFM69 **register values**, not code to port as-is.
- Target radio config: packet mode, fixed length 0 (unlimited), sync word off, preamble 0, FSK
  with no shaping, deviation 4500 Hz, 1200 bps, TX power at minimum.
- Upstream register values (`radio.cpp`): RegDataModul = packet | FSK | no shaping;
  Bitrate `0x682B` (1200 bps); Fdev = 74 (4517 Hz); RxBw `0x55`, AfcBw `0x8B` (RX only);
  PacketConfig1 = fixed, DC-free none, CRC off, CRC auto-clear off, no address filter;
  PayloadLength = 0; preamble 0; SyncConfig = 0; FifoThresh = TxStartCondition NotEmpty |
  48. The FIFO loop writes 64 bytes, enters TX, tops up 16 bytes whenever FifoLevel and
  FifoFull are both clear, waits for FifoNotEmpty to drop, then goes to standby. Upstream
  re-inits the radio at most every 5 min and waits at least 4 s between frames.
- `PagerClient` is not used for TX. See protocol.md §RadioLib POCSAG layer.

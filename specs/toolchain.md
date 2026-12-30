# Toolchain

- PlatformIO in VS Code, C++17, Unity for host tests.
- Environments, see `platformio.ini`:
  - `native`: library tests. No RadioLib here, so `lib/starmeteo/` can't depend on it by accident.
  - `native_radiolib`: POCSAG cross-check against RadioLib, radio driver, one-shot and sensor session tests.
  - `wiring_check`: checks the radio wiring on the board, never transmits.
  - `native_weather`: Open-Meteo and Météo-France parsers, with ArduinoJson.
  - `esp32c6`: operational firmware. Dry runs only for now.
  - `station_test`: manual tests on the station (validation.md step 5). **Can transmit on air.**
- `pio test` runs the three host environments. Don't run them as two parallel `pio` commands: they
  share `.pio/build`, and one may try to clean it under the other.
- `tools/golden/generate.sh` regenerates `test/test_golden/golden_vectors.h` from CelebWeather's
  unmodified encoder (downloaded at a pinned commit, checksums verified).

## ESP32-C6 platform

The C6 needs Arduino-ESP32 core **3.x** (ESP-IDF 5.x). The official `espressif32` platform does
not ship it, and the stock board definitions reject `framework = arduino`. Use the community
**pioarduino** fork:

See the `[board]` section of `platformio.ini`.

- **Pin: `55.03.37`** (core 3.3.7, ESP-IDF 5.5.2), changed on 2026-12-24. `55.03.313` was the first
  choice, but from `55.03.38` on the platform needs PlatformIO Core 6.1.19 or later (6.2.0 from
  `55.03.312`), and the installed 6.1.18 is shared with other projects. Core 4.0 (`61.04.00`) stays
  out until it has had a few patch releases.
- **Flash size:** our board has 4 MB, the `esp32-c6-devkitc-1` profile assumes 8 MB. Without the
  override in `platformio.ini` the firmware reboots in a loop with "Detected size(4096k) smaller
  than the size in the binary image header(8192k)".
- **USB:** use the port labelled USB. A serial program that opens the port with DTR and RTS asserted
  can hold the board in reset. `pio device monitor` is not meant to, but if the output stays empty,
  try `--dtr 0 --rts 0`.
- RadioLib: pin `jgromes/RadioLib@8.0.0` (latest, 2026-11-07).
- ArduinoJson: pin `bblanchon/ArduinoJson@7.4.3`. Wi-Fi, web server and HTTPS come with the core.
- **Partitions:** `min_spiffs.csv`, 1.9 MB for the program instead of 1.25 MB. NVS is at the same place as
  in `default.csv`, so settings and test counts survive a switch between the two.
- **Don't raise `CORE_DEBUG_LEVEL`** in `esp32c6`: the web server would print the Wi-Fi password and the
  Météo-France key.
- `pio` lives at `~/.platformio/penv/bin/pio` and is not on `PATH`.
- Core 3.x breaks compatibility with 2.x. Snippets ported from 2.x code may need Espressif's
  2.x→3.0 migration guide.

## Operational firmware

| Where | What |
|---|---|
| `lib/relay/` | When to transmit and download, frames of a sequence, checks on the settings. No dependencies |
| `lib/weather_api/` | Parses the Open-Meteo and Météo-France answers |
| `src/firmware/` | Wi-Fi, web pages, downloads, flash, LED, radio loop |

- **Two tasks.** The Arduino loop owns the radio, the schedule, the button and the LED, under a 3 s
  watchdog, and never waits for the network. The `network` task does everything else. They only share
  `State`. If the network task is silent for 10 minutes, the board restarts.
- **Schedule:** 00:01, 06:01, 12:01 and 18:01 local time, up to 90 s late. The planned time is saved in
  flash *before* sending, so a crash can't repeat it. A failed sequence is not repeated.
- **Forecast:** older than 24 h or missing, only `0xE` and `0xF` are sent. If it is missing or too old
  at the planned time, the transmission waits for it for up to 60 s.
- **Downloads:** one per hour and per source, at a minute chosen at random (10 to 49), never from 3 minutes
  before to 2 minutes after a transmission, except for the first one. After a failure: 1, 5, then every
  15 minutes. A bad answer never replaces good data. Certificates are checked against the core's
  bundle. HTTP/1.0, so that answers are not chunked, and a chunked one is refused.
- **Setup:** network `StarMeteo`, 10 minutes, at first start or with BOOT held for 5 s. Its password is random,
  kept in flash and printed only on the serial console. Settings can't be changed outside this mode.
- **Secrets:** the Wi-Fi password and the key are in NVS, not encrypted, and never shown on a page or in the log.
- **LED:** blue = setup needed or open, red = radio error, orange = no Wi-Fi or data older than 3 h, off =
  all is well.
- **Serial commands:** `status`, `send` (dry run), `download`, `setup`.
- Known limits: the web server has no limit on request size or duration, so a device on the local
  network could make the board restart.

## Radio library

- Use **RadioLib**. It is maintained, supports the C6, and provides `PagerClient`. RadioHead
  (`RH_RF69`, used by CelebWeather) predates the C6 and may need RISC-V patches.
- CelebWeather's [`src/radio.cpp`](https://github.com/obones/CelebWeather/blob/main/src/radio.cpp)
  is the authoritative source of RFM69 **register values**, not code to port as-is.
- **Driver:** `lib/pager_radio/`. RadioLib resets the chip, finds it and applies its defaults. We
  write every register that matters ourselves (table in `pager_radio.cpp`) and read it back, because
  RadioLib rounds the bit rate and deviation down, and can't select unlimited length.
- Upstream register values (`radio.cpp`): RegDataModul = packet | FSK | no shaping;
  Bitrate `0x682B` (1200 bps); Fdev = 74 (4517 Hz); PacketConfig1 = fixed, no DC-free coding, CRC
  off, CRC auto-clear off, no address filter; PayloadLength = 0 (unlimited); preamble 0;
  SyncConfig = 0; FifoThresh = TxStartCondition NotEmpty | 48. Ours differ only in TX power, see
  regulatory.md.
- **FIFO:** 64 bytes, then transmit mode, then 16 more whenever 48 or fewer are left. The flags are
  polled over SPI every millisecond. The FIFO lasts 320 ms, so an interrupt would bring nothing.
  DIO0 and DIO1 are wired but unused.
- **Last byte:** the FIFO reads empty while its last byte is still being sent. Upstream stops there
  and cuts it. We add a filler byte, so the frame is complete when the FIFO reads empty.
- **Stuck transmitter:** in unlimited-length mode the chip keeps transmitting with an empty FIFO,
  for example after a crash (measured on 2026-12-24, amplifiers off). RegAutoModes = `0xED` makes it
  go to standby as soon as the FIFO is empty, also confirmed on the chip. Upstream could not get
  AutoModes to *start* a transmission. We only use it to stop one.
- RadioLib 8.0.0's `RADIOLIB_RF69_EXIT_COND_*` constants are in the wrong bits (7-5 instead of 4-2),
  so the driver defines its own.
- `PagerClient` is not used for TX. See protocol.md §RadioLib POCSAG layer.

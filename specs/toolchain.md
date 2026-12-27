# Toolchain

- PlatformIO in VS Code, C++17, Unity for host tests.
- Environments, see `platformio.ini`:
  - `native`: library tests. No RadioLib here, so `lib/starmeteo/` can't depend on it by accident.
  - `native_radiolib`: POCSAG cross-check against RadioLib, radio driver, one-shot and sensor session tests.
  - `wiring_check`: checks the radio wiring on the board, never transmits.
  - `esp32c6`: firmware.
- `pio test` runs both host environments. Don't run them as two parallel `pio` commands: they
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
- `pio` lives at `~/.platformio/penv/bin/pio` and is not on `PATH`.
- Core 3.x breaks compatibility with 2.x. Snippets ported from 2.x code may need Espressif's
  2.x→3.0 migration guide.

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

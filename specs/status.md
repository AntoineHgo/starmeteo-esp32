# Project status

This file is kept up to date: tick off milestones and record answers as they come in.

## Milestones

Get the user's approval on a plan before starting each milestone.

- [x] **1. Research.** Done 2026-12-20. Q3 deferred to milestone 5.
      Read protocol.md and radio.cpp end to end, answer the open questions,
      settle the RadioLib vs. hand-built bitstream question, and write a short plan.
- [x] **2. Encoder + host tests.** Done 2026-12-24. `lib/starmeteo/`, no dependencies. Given a
      local time and already-parsed hourly values, it emits the exact byte stream for `0xF`,
      `0x0`, `0x4` and `0xE`. JSON parsing belongs to milestone 6.
- [x] **3. Radio layer.** Done 2026-12-24, nothing sent on air. `lib/pager_radio/` and a serial
      console in `src/firmware/`, checked on the real chip with its amplifiers off. See
      [toolchain.md](toolchain.md).
- [x] **4. Bench validation.** RF loopback skipped, decided 2026-12-24. See step 4 of
      [validation.md](validation.md).
- [ ] **5. Station bring-up** and the cold-start sequence. First frames on air.
- [ ] **6. Operational firmware.** Wi-Fi config portal, NTP, Open-Meteo + vigilance fetch, the
      00/06/12/18 cadence, retries, and a status indicator for the last successful
      transmission. Optional: MQTT state for Home Assistant.

## Open questions

Ask the user, who has the physical devices. Don't guess.

| # | Question | Answer |
|---|---|---|
| 1 | Does the WD-9520F support advanced vigilance (orange/red + scrolling text)? This decides whether `0xE` carries content or only wakes the station. | No. `0xE` is only a wake-up frame (N = 0). The `0x0` alert bits (AVIS DE TEMPETE) are the only alert path. The M windows are not needed. |
| 2 | How many forecast days does it display (4/5/6)? | Today + 3 days (4 days). The `0x0` frame still carries 6, and the station is expected to ignore the extra days. |
| 3 | Does it accept the `0x0` long frame, or only `0x4`? | Unknown. Verify at milestone 5: try `0x0` first, fall back to `0x4`. See protocol.md §Frame type for a 4-day station. |
| 4 | Which department number should it show? | 31 |
| 5 | Is DIO2 on the bench receiver wired to a GPIO? | No (corrected 2026-12-24). Only DIO0 is wired, to GPIO3. The RF loopback uses packet-mode RX instead, see Q12. |
| 6 | Can `PagerClient::transmit()` carry the 6-bit payload unchanged, or is `transmitDirect()` with a hand-built bitstream needed? | Data path yes (ASCII mode is plain 7-bit packing), but its bit-banged modulation is unsuitable. Proposed: build the full POCSAG byte stream in `lib/starmeteo/` and stream it through the RFM69 FIFO. See protocol.md. Accepted 2026-12-20. |
| 7 | Project licence: GPL-3.0 (allows porting CelebWeather code), or a clean-room rewrite under a permissive licence? | GPL-3.0 |
| 8 | Exact C6 board (DevKitC-1, DevKitM-1, other)? Decides the pinout in hardware.md. | ESP32-C6-DevKitC-1, with 4 MB of flash (chip revision v0.2). |
| 9 | Reproduce upstream's dropped trailing nibble byte for byte (proposed), or pad to send it? | Reproduce byte for byte. |
| 10 | Pin pioarduino `55.03.313` (core 3.3.x, proposed) or `61.04.00` (core 4.0)? | `55.03.37`, changed on 2026-12-24: `55.03.313` needs PlatformIO 6.2, see toolchain.md. |
| 11 | Bench receiver: which ESP32 variant/board? On a classic ESP32, GPIO3 is UART0 RX and DIO0 would fight the USB-UART TX line. | ESP32-C6-DevKitC-1. GPIO3 is not a strapping, USB or flash pin on the C6, so it is fine. |
| 12 | RF loopback: wire DIO1 + DIO2 for RadioLib direct RX, or keep the current wiring and use packet-mode RX keyed on the POCSAG sync word? | B: packet-mode RX, no rewiring (decided 2026-12-24). Then skipped altogether the same day, see validation.md step 4. |
| 13 | Does the station expect the high or the low temperature first? | High first for now, as on the original network. Confirm at milestone 5 with clearly different values. |

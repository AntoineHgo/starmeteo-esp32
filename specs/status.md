# Project status

This file is kept up to date: tick off milestones and record answers as they come in.

## Milestones

Get the user's approval on a plan before starting each milestone.

- [ ] **1. Research.** Read protocol.md and radio.cpp end to end, answer the open questions,
      settle the RadioLib vs. hand-built bitstream question, and write a short plan.
- [ ] **2. Encoder + host tests.** `lib/starmeteo/`, no Arduino dependencies. Given a timestamp
      and an Open-Meteo response, it emits the exact byte stream for `0xF`, `0x0` and `0xE`.
- [ ] **3. Radio layer.** RFM69CW init with the reference register values, plus the FIFO
      feeding loop. See [toolchain.md](toolchain.md).
- [ ] **4. Bench validation.** Steps 1–3 of [validation.md](validation.md).
- [ ] **5. Station bring-up** and the cold-start sequence.
- [ ] **6. Operational firmware.** Wi-Fi config portal, NTP, Open-Meteo + vigilance fetch, the
      00/06/12/18 cadence, retries, and a status indicator for the last successful
      transmission. Optional: MQTT state for Home Assistant.

## Open questions

Ask the user, who has the physical devices. Don't guess.

| # | Question | Answer |
|---|---|---|
| 1 | Does the WD-9520F support advanced vigilance (orange/red + scrolling text)? This decides whether `0xE` carries content or only wakes the station. | |
| 2 | How many forecast days does it display (4/5/6)? | |
| 3 | Does it accept the `0x0` long frame, or only `0x4`? | |
| 4 | Which department number should it show? | |
| 5 | Is DIO2 on the bench receiver wired to a GPIO? | |
| 6 | Can `PagerClient::transmit()` carry the 6-bit payload unchanged, or is `transmitDirect()` with a hand-built bitstream needed? | |

# Star Météo Revival — Agent Brief

## Context

French La Crosse Technology "Star Météo" weather stations (WD-xxxx range, sold 2007–2021)
received forecasts over the **POCSAG paging network** operated by e*Message France around
466 MHz. That operator was liquidated in January 2026 and the broadcast stopped for good in
May 2026 — the hardware is intact, it simply has nothing to listen to any more.

Goal: rebuild a **local, low-power transmitter** that feeds one station with forecasts
pulled from Open-Meteo, using an already reverse-engineered protocol.

## ⚠️ Regulatory constraint (read first, non-negotiable)

466.206250 MHz is **not** a licence-free band in France. It is allocated to paging and the
network is still operated for professional customers. Transmitting on it without
authorisation is an unlawful use of frequencies (CPCE, enforced by ANFR).

Consequences for every design decision:

- Output power stays at the **minimum the hardware allows** (-12 dBm on an RFM69CW). Never
  raise it "to see if it helps" — fix the antenna or move the transmitter instead.
- Target range is **one room**, not the house.
- Never transmit continuously. The protocol needs a few seconds of airtime per hour.
- When debugging, prefer a very short wire over a tuned antenna.

If a proposed change increases radiated power, flag it explicitly and ask before doing it.

## Hardware

**Transmitter (the build):**

| Item | Notes |
|---|---|
| ESP32-**C6** dev board | RISC-V, 3.3 V, Wi-Fi 6. Needs Arduino core 3.x — see Toolchain. |
| RFM69CW, 433 MHz variant | SX1231, PLL covers 424–510 MHz, PA0, -18…+13 dBm |
| La Crosse **WD-9520F** (2009) | the target device |

**Bench receiver (already wired, for validation):**

| Item | Notes |
|---|---|
| ESP32 + RFM69**HW** 868 MHz | Same SX1231 → can receive at 466 MHz, badly matched but fine at bench range |

An Arduino Uno is also available but is **not** used: no network stack, 2 KB SRAM, and 5 V
logic that would require level shifting into the RFM69. Ignore it unless the C6 fails.

No SDR receiver — see "Validation".

## Architecture

```
Open-Meteo + Météo-France ──► ESP32-C6 ──SPI──► RFM69CW ))) 466.206 MHz ──► WD-9520F
                                  │
                                  └── NTP, scheduling, web config portal
```

All-in-one firmware, same shape as the reference project. One structural requirement:

**Write the frame encoder as plain, dependency-free C++** (no `Arduino.h`, no SPI, no
network) in `lib/starmeteo/`. The protocol is where the bugs will be — custom 6-bit
character table, nibble repacking, three checksum variants, BCD date quirks — and all of it
is pure data transformation. Keep it testable on the host via PlatformIO's `[env:native]`
with Unity, and let the firmware merely call into it. Do not interleave protocol logic with
radio or Wi-Fi code.

## Toolchain (ESP32-C6 specific — read before creating the project)

The C6 requires Arduino-ESP32 core **3.x**, which the official PlatformIO `espressif32`
platform does not ship; stock board definitions reject `framework = arduino` outright. Use
the community **pioarduino** fork:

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

Check for a newer pioarduino release tag before pinning. Note that core 3.x is a breaking
change from 2.x (ESP-IDF 5.x) — consult Espressif's 2.x→3.0 migration guide if porting any
snippet from the reference project.

**Radio library:** the reference project uses RadioHead (`RH_RF69`), which predates the C6
and may need patching for RISC-V. Prefer **RadioLib**, which is actively maintained, covers
the C6, and provides `PagerClient` for the POCSAG layer. Treat `radio.cpp` from the
reference project as the authoritative source of *register values*, not as code to port
verbatim.

Open question for the agent to resolve early: `PagerClient::transmit()` has a binary
overload, but it still applies its own BCD/ASCII encoding layer. Determine from the RadioLib
source whether it can carry the Star Météo 6-bit payload untouched, or whether the bitstream
must be built by hand and pushed through `transmitDirect()`. Decide before writing the
radio layer.

## References

| Resource | Why |
|---|---|
| https://github.com/obones/CelebWeather | Working ESP32+RFM69 implementation (GPL-3.0). Primary reference. |
| https://github.com/obones/CelebWeather/blob/main/doc/protocol.md | **The protocol spec.** Read in full before writing any encoder. |
| https://github.com/obones/CelebWeather/blob/main/doc/icons.md | Weather icon code table |
| https://github.com/obones/CelebWeather/blob/main/src/radio.cpp | Exact RFM69 register setup + FIFO streaming loop |
| https://forum.tetrahub.net/decodage-meteo/ | Community reverse-engineering thread (origin of the spec) |
| https://github.com/AaronJackson/rfm69-pocsag | Minimal RFM69 POCSAG transmitter |
| https://github.com/jgromes/RadioLib | Recommended radio library; `PagerClient` docs |
| https://github.com/pioarduino/platform-espressif32 | PlatformIO platform for the C6 |
| https://open-meteo.com/en/docs | Forecast source, no API key |
| https://portail-api.meteofrance.fr/web/fr/api/DonneesPubliquesVigilance | Vigilance levels, free key required |
| https://www.lacrossetechnology.fr/telechargement.html | WD-9520F manual — needed for the open questions |

## Protocol summary (verify against `protocol.md`, do not trust this table alone)

**Physical:** FSK, carrier 466.206250 MHz, deviation 4500 Hz, 1200 bps, no Gaussian shaping.
Bit polarity matters — the station silently ignores inverted frames.

**Network:** POCSAG, RIC **25176**, function **3**, alphanumeric mode, standard batch /
sync / idle words.

**Presentation:** each character carries 6 bits through a custom lookup table; those 6-bit
values are re-packed into 4-bit nibbles, which is what the application layer addresses.

**Application frames:**
- `0xF` — date/time + department list + listen interval
- `0x0` — long forecast: 6 days, BCD temperatures offset by +40, 5 icons/day, rain
  probability as a 15-level enum
- `0x4` — short forecast (4 days, observed only for dept 75, probably ignore)
- `0xE` — detailed vigilance, also used as a wake-up frame

Checksums: sum of nibbles over the defined span into a **uint8 initialised to 7**, natural
overflow, truncated to one or two nibbles depending on the field.

**Timing:** the station only listens ~4 minutes at 00:00 / 06:00 / 12:00 / 18:00, plus short
windows on minutes divisible by 10. A missed frame means 6 hours of stale display, so the
schedule in `protocol.md` §Temporalité must be followed precisely. Send each frame several
times.

## Wiring

Both modules are 3.3 V, same voltage as the C6 — no level shifting anywhere. The C6's GPIO
matrix means pins are free to choose, but several are spoken for:

- **GPIO12 / GPIO13** — native USB D-/D+
- **GPIO24–30** — SPI flash
- **GPIO4, 5, 8, 9, 15** — strapping pins, avoid for RESET/NSS (a module pulling one at boot
  changes the boot mode)

The reference project's pinout (CS=5, RST=4, INT=13) hits three of these. Do not copy it.
Pick from the remaining GPIOs, confirm against the specific board's pinout diagram, and
document the chosen mapping in the README.

Also:
- 100 nF decoupling **at the module** plus ~100 µF bulk on the 3.3 V rail. Wi-Fi TX current
  spikes on the C6 are the likely cause of any intermittent SPI weirdness.
- Antenna: **16 cm** of stiff wire (λ/4 at 466 MHz). Shorten it deliberately if range turns
  out to exceed what is needed.

## Validation

The station is a poor oracle: it listens 4 minutes every 6 hours and reports nothing. Build
the test chain inside-out and do not skip to step 4.

1. **Host unit tests.** `[env:native]` + Unity against the worked examples in
   `protocol.md`: character table, nibble packing, all three checksum variants, BCD date
   edge cases (hours 10–19 steal a digit from the tens-of-minutes field). No hardware.
2. **Cross-check the POCSAG layer.** Encode the same payload with RadioLib's `PagerClient`
   or `multimon-ng`'s encoder and diff the bitstreams.
3. **RF loopback — the key step.** Use the existing ESP32 + RFM69HW 868 as a receiver tuned
   to 466.206 MHz, in continuous/direct mode, and decode what the transmitter actually
   emits. This validates carrier frequency, deviation and **bit polarity** independently of
   the La Crosse layer. Two caveats:
   - The receiver needs the raw data line (DIO2 in continuous mode) wired to a GPIO. Check
     whether the existing wiring exposes it; if not, that one wire is the prerequisite.
   - At 30 cm the receiver front-end will be hammered. Separate them by a metre or more, or
     use deliberately bad antennas on both ends.
4. **Station bring-up.** Follow the cold-start sequence in `protocol.md` §Temporalité:
   batteries in the outdoor sensor, then the station, long-press Set, then force a refresh
   ~50 s later.

An RTL-SDR (~30 €) would make step 3 a direct measurement and would expose the module's
crystal offset — ±10 ppm at 466 MHz is ±4.7 kHz, more than the 4500 Hz deviation itself.
Mention this once, then proceed without it; step 3 covers most of the same ground.

## Open questions — resolve before writing the encoder

1. **Does the WD-9520F support the advanced vigilance display** (orange/red indicators +
   scrolling text)? That decides whether `0xE` frames carry real content or serve only as
   wake-up frames, and whether the "AVIS DE TEMPETE" bits in `0x0` are the only alert path.
   The manual on the La Crosse download page should settle it.
2. How many forecast days does this model display (4, 5 or 6)?
3. Does it accept the `0x0` long frame, or only `0x4`?
4. Which department number should the station show?
5. Does the bench receiver's existing wiring expose RFM69 DIO2?

Ask rather than guess — the user has the physical devices.

## Milestones

Get the plan approved before each milestone rather than producing large amounts of code up
front.

1. **Research.** Read `protocol.md` and `radio.cpp` end to end. Answer the open questions.
   Settle the RadioLib-vs-handmade-bitstream question. Produce a short written plan.
2. **Encoder + host tests.** `lib/starmeteo/`, no Arduino dependencies. Deliverable: given a
   timestamp and an Open-Meteo response, emit the exact byte stream for `0xF`, `0x0`, `0xE`.
3. **Radio layer.** RFM69CW init per the reference register values (packet mode, fixed
   length = 0 for unlimited, sync word off, preamble 0, FSK no shaping, deviation 4500 Hz,
   1200 bps, **TX power at minimum**), plus the FIFO-feeding loop.
4. **Bench validation** (steps 1–3 above).
5. **Station bring-up** and the cold-start sequence.
6. **Operational firmware.** Wi-Fi config portal, NTP, Open-Meteo + vigilance fetch, the
   00/06/12/18 cadence, retries, and a status indicator for last successful transmission.
   Optional: expose state to Home Assistant over MQTT.

## Working conventions

- C++17 for firmware and encoder. PlatformIO in VS Code. Unity for host tests.
- The user is a C++/Python developer (PX4 drone shows) — skip beginner explanations, be
  direct about trade-offs, say plainly when something is unknown rather than guessing.
- The reference project is GPL-3.0; respect it if any code is derived from it.
- Answer in French if the user writes in French.

# Hardware and wiring

## Transmitter (the build)

| Item | Notes |
|---|---|
| ESP32-C6 dev board | RISC-V, 3.3 V, Wi-Fi 6. Needs Arduino core 3.x, see [toolchain.md](toolchain.md). |
| RFM69CW, 433 MHz variant | SX1231, PLL covers 424–510 MHz, PA0, -18…+13 dBm. Has a soldered 433 MHz antenna. |
| La Crosse WD-9520F (2009) | the target station |

## Bench receiver (for validation)

| Item | Notes |
|---|---|
| ESP32-C6-DevKitC-1 + RFM69HW 868 MHz | Same SX1231, so it can receive at 466 MHz. Badly matched, but fine at bench range. Has an 868 MHz antenna. SCK 6, MOSI 7, MISO 2, NSS 10, DIO0 3. RESET, DIO1 and DIO2 are not wired, and the wiring stays as is. It runs another program, in daily use, and is reached over Wi-Fi: **do not overwrite it.** Best left out of this project. |

No SDR is available. An Arduino Uno is on hand but out of scope (no network stack, 2 KB SRAM,
5 V logic). Ignore it unless the C6 fails.

## ESP32-C6 pin constraints

All parts run at 3.3 V, so no level shifting is needed. **Do not use** these pins for the RFM69:

- GPIO12/13: native USB D-/D+
- GPIO24–30: SPI flash
- GPIO4, 5, 8, 9, 15: strapping pins, never for RESET or NSS (a module pulling one at boot
  changes the boot mode)

CelebWeather's pinout (CS=5, RST=4, INT=13) conflicts with these, so don't copy it. Pick from
the remaining GPIOs, check the specific board's pinout diagram, and record the chosen mapping
below and in the README.

### Chosen pin mapping

Board: **ESP32-C6-DevKitC-1**. The code uses `include/pins.h`, keep both in sync.

| Signal | RFM69CW pin | C6 GPIO | C6 header | Why |
|---|---|---|---|---|
| 3.3 V | 2 | 3V3 | J1-1 | **never 5 V** |
| GND | 3 and 14 | G | J3-1, J3-12 or J1-15 | |
| NSS | 7 | 18 | J3-10 | Arduino core default `SS` |
| MOSI | 5 | 19 | J3-9 | default `MOSI` |
| MISO | 8 | 20 | J3-8 | default `MISO` |
| SCK | 6 | 21 | J3-7 | default `SCK` |
| RESET | 13 | 22 | J3-6 | free, not strapping. Active **high** |
| DIO0 | 9 | 23 | J3-5 | PacketSent (optional) |
| DIO1 | 11 | 2 | J1-12 | FIFO level/not-empty, only if FIFO refill uses interrupts |
| ANA | 1 | none | none | soldered 433 MHz antenna. It is close to tuned at 466 MHz, see [regulatory.md](regulatory.md) |

DIO3 (4), DIO2 (10) and DIO5 (12) stay unconnected. Module seen from above, chip side up:

```
 8 MISO  |          | NSS   7
 9 DIO0  |          | SCK   6
10 DIO2  |          | MOSI  5
11 DIO1  |  RFM69CW | DIO3  4
12 DIO5  |          | GND   3
13 RESET |          | 3.3V  2
14 GND   |          | ANA   1
```

Mistakes to avoid: DIO2 sits between DIO0 and DIO1, and the antenna pin is right next to 3.3 V.

Sources: HopeRF "Application example for RFM69CW replacing RFM12B" (module), Espressif
ESP32-C6-DevKitC-1 user guide (headers).

### Checking the wiring

`pio run -e wiring_check -t upload`, then `pio device monitor`, with the cable in the board's port
labelled **USB**. It tests SPI, RESET, DIO0 and DIO1 every 3 s and names the wire to look at. It never
transmits: it has no transmit code and switches the power amplifiers off.

**Passed on 2026-12-24** on the transmitter board: chip version 0x24, no SPI errors, RESET, DIO0 and
DIO1 all good.

The onboard BOOT button (GPIO9) is read after boot: a short press sends a sequence now, for the cold-start
sequence, and 5 s open the setup network. The onboard RGB LED (GPIO8) shows the state, see
[toolchain.md](toolchain.md) §Operational firmware.

## Power and RF

- 100 nF decoupling at the module, plus about 100 µF of bulk capacitance on the 3.3 V rail.
  Wi-Fi TX current spikes on the C6 are the first suspect for intermittent SPI faults.
- Antenna and power limits: see [regulatory.md](regulatory.md).
- Crystal error: ±10 ppm is about ±4.7 kHz at 466 MHz, which is more than the deviation itself.
  Suspect it when frames are received inconsistently.

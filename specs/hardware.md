# Hardware and wiring

## Transmitter (the build)

| Item | Notes |
|---|---|
| ESP32-C6 dev board | RISC-V, 3.3 V, Wi-Fi 6. Needs Arduino core 3.x, see [toolchain.md](toolchain.md). |
| RFM69CW, 433 MHz variant | SX1231, PLL covers 424–510 MHz, PA0, -18…+13 dBm |
| La Crosse WD-9520F (2009) | the target station |

## Bench receiver (for validation)

| Item | Notes |
|---|---|
| ESP32-C6-DevKitC-1 + RFM69HW 868 MHz | Same SX1231, so it can receive at 466 MHz. Badly matched, but fine at bench range. Only DIO0 is wired, to GPIO3. DIO1 and DIO2 are not wired, and the wiring stays as is. SPI/RESET pins still to be recorded. |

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

Board: **ESP32-C6-DevKitC-1**. GPIO 18–23 are on header J3, GPIO2 on J1. Check the silkscreen when wiring.

| RFM69CW | C6 GPIO | Why |
|---|---|---|
| NSS | 18 | Arduino core default `SS` |
| MOSI | 19 | default `MOSI` |
| MISO | 20 | default `MISO` |
| SCK | 21 | default `SCK` |
| RESET | 22 | free, not strapping |
| DIO0 | 23 | PacketSent (optional) |
| DIO1 | 2 | FIFO level/not-empty, only if FIFO refill uses interrupts |

The onboard BOOT button (GPIO9) can be read after boot and serve as "Force refresh" for the
cold-start sequence. The onboard RGB LED (GPIO8) can serve as the status indicator.

## Power and RF

- 100 nF decoupling at the module, plus about 100 µF of bulk capacitance on the 3.3 V rail.
  Wi-Fi TX current spikes on the C6 are the first suspect for intermittent SPI faults.
- Antenna and power limits: see [regulatory.md](regulatory.md).
- Crystal error: ±10 ppm is about ±4.7 kHz at 466 MHz, which is more than the deviation itself.
  Suspect it when frames are received inconsistently.

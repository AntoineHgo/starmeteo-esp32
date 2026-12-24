# Regulatory constraint: RF power and airtime

466.206250 MHz is **not** licence-free in France. It is a paging allocation that professional
customers still use, so unauthorised transmission breaks the CPCE rules that ANFR enforces.
This constraint drives every RF design decision in the project.

## Rules

- TX power stays at the **lowest level the hardware and RadioLib accept**: PA0 only, at
  **-18 dBm**. RadioLib 8.0.0 `RF69::setOutputPower(-18, false)` accepts it and writes
  `PA0_ON | 0` to RegPaLevel. CelebWeather uses -12 dBm (RadioHead `setTxPower(-12)`), which is
  where the brief's figure comes from. We start 6 dB lower.
- Never raise power to fix range. Fix the antenna or move the transmitter instead.
- Target range is **one room**, not the house.
- **No continuous transmission.** The protocol needs only a few seconds of airtime per hour.
- When debugging, prefer a very short wire over a tuned antenna. The nominal λ/4 at 466 MHz is
  16 cm. Shorten it on purpose if range turns out to exceed the room.

## Airtime budget (upstream schedule, frame sizes in protocol.md)

| Window | Frames | Per window | Per day |
|---|---|---|---|
| H (00/06/12/18) | `0xE` + `0xF` + `0x0` | 4.35 s | 17 s |
| M (every minute divisible by 10) | `0xF` + 3 × `0xE` | 4.6 s | ~11 min (0.77 % duty) |

The M windows dominate, and per upstream they only matter for stations with advanced
vigilance. The WD-9520F has none, so **M windows are not transmitted**. The budget is the
H sequence only, about 17 s/day plus a cold start when the station is re-paired.

## Changes that count as "increasing radiated power"

All of these must be flagged and approved by the user before they are made:

- PA level, PA mode (PA1/PA2/high-power), or the over-current limit
- antenna length or type, or anything matched/tuned
- duty cycle, number of repeats, or new transmission windows
- any continuous-wave or test-tone mode

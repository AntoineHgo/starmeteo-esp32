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

## Limits built into the driver

`lib/pager_radio/` enforces these, whatever the rest of the firmware asks for:

- In transmit mode, `RegPaLevel` is either `0x00` (dry run, amplifiers off) or `0x80` (PA0, -18 dBm).
  It is read back just before transmitting. The chip's reset value is `0x9F` (+13 dBm), but it is in
  standby then, and the driver switches the amplifiers off.
- At least 4 s between two frames, and at most 20 s on air in any hour. Failed frames count.
- These limits hold across crashes and reboots: each frame is logged before it starts, in RTC memory.
  After a reboot, logged frames count for a full hour again, and the first frame waits 4 s. A **power
  cut** erases the log, so firmware must never send just because it has booted.
- One frame is at most 308 bytes (2.05 s), with a timeout.
- The radio stops by itself when its FIFO runs dry, at most 0.43 s after a crash. A watchdog also
  reboots the board after 3 s, and the firmware resets the radio first thing at boot.

A **dry run** enters transmit mode with every amplifier off. It is approved for bench tests. Any
leakage has not been measured.

## Changes that count as "increasing radiated power"

All of these must be flagged and approved by the user before they are made:

- PA level, PA mode (PA1/PA2/high-power), or the over-current limit
- antenna length or type, or anything matched/tuned
- duty cycle, number of repeats, or new transmission windows, including the driver's limits
- any continuous-wave or test-tone mode

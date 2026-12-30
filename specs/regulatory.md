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
  cut** erases the log, and the RST button probably does too, so firmware must never send just
  because it has booted.
- One frame is at most 308 bytes (2.05 s), with a timeout.
- The radio stops by itself when its FIFO runs dry, at most 0.43 s after a crash. A watchdog also
  reboots the board after 3 s, and the firmware resets the radio first thing at boot.

### Station test (approved 2026-12-27)

- At most **4 sequences on air in total**, 17.5 s, at -18 dBm. More needs a new approval.
- The transmitter's 433 MHz antenna is soldered and stays in place, approved for these 4 sequences
  only. Daily use needs its own decision.
- Each sequence is armed over serial, then sent by pressing BOOT. Arming lasts 10 minutes and allows
  one sequence (`lib/pager_radio/src/one_shot.h`).
- The firmware keeps the number of attempts in flash, so it survives reboots, power cuts and normal
  uploads. Erasing the flash resets it, so also write each attempt down in status.md.

### Simulated outdoor sensor, 868 MHz (approved 2026-12-27)

The station's own sensor is missing, so our board can stand in for it. This band is licence-free:
868.0-868.6 MHz allows 25 mW ([ANFR table](https://www.anfr.fr/fileadmin/mediatheque/documents/PMR/Table-SRD_FR.pdf))
and a duty cycle below 1 % ([CEPT text](https://docdb.cept.org/download/2369), not checked in the
French decision itself). We stay far below both:

- -18 dBm, PA0 only, soldered 433 MHz antenna. No higher level exists in the firmware.
- One packet every 2 s, 9.2 ms each, about 0.46 % (raised from 0.36 % and approved on 2026-12-27, with
  the move from 868.20/868.23 MHz to 868.26, 868.30 and 868.34 MHz). The driver requires 1.9 s
  between packets, also after a reboot, which alone keeps it under 0.6 %.
- Sessions of 20 minutes at most, and **3 sessions in total**, counted in flash. Started only by the
  serial command `sensor air`, never at boot (`lib/pager_radio/src/sensor_session.h`).
- The 466 MHz limits are separate and unchanged. The sensor pauses during a pager sequence.

### Operational firmware

`src/firmware/` only ever uses `Output::DryRun`. `OnAir` must not appear there until daily use is
approved. Without a repeat after a failure, it can't exceed the H budget above, apart from the sequences
started by hand with BOOT, which the hourly limit covers.

### Dry runs

A **dry run** enters transmit mode with every amplifier off. It is approved for bench tests. Any
leakage has not been measured.

## Changes that count as "increasing radiated power"

All of these must be flagged and approved by the user before they are made:

- PA level, PA mode (PA1/PA2/high-power), or the over-current limit
- antenna length or type, or anything matched/tuned
- duty cycle, number of repeats, or new transmission windows, including the driver's limits
- any continuous-wave or test-tone mode

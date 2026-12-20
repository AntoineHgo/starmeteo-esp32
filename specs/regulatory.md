# Regulatory constraint: RF power and airtime

466.206250 MHz is **not** licence-free in France. It is a paging allocation that professional
customers still use, so unauthorised transmission breaks the CPCE rules that ANFR enforces.
This constraint drives every RF design decision in the project.

## Rules

- TX power stays at the **lowest level the hardware and RadioLib accept**: PA0 only. The
  RFM69CW's PA0 range goes down to -18 dBm. (The original brief says "-12 dBm", which
  contradicts its own hardware table; check the datasheet and RadioLib's accepted range.)
- Never raise power to fix range. Fix the antenna or move the transmitter instead.
- Target range is **one room**, not the house.
- **No continuous transmission.** The protocol needs only a few seconds of airtime per hour.
- When debugging, prefer a very short wire over a tuned antenna. The nominal λ/4 at 466 MHz is
  16 cm. Shorten it on purpose if range turns out to exceed the room.

## Changes that count as "increasing radiated power"

All of these must be flagged and approved by the user before they are made:

- PA level, PA mode (PA1/PA2/high-power), or the over-current limit
- antenna length or type, or anything matched/tuned
- duty cycle, number of repeats, or new transmission windows
- any continuous-wave or test-tone mode

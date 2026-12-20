# Star Météo protocol: working notes

The source of truth is CelebWeather's
[`doc/protocol.md`](https://github.com/obones/CelebWeather/blob/main/doc/protocol.md).
Read it in full before writing or changing encoder code. The notes below summarise it and are
**not** a substitute for it. Icon codes are listed in
[`doc/icons.md`](https://github.com/obones/CelebWeather/blob/main/doc/icons.md).

## Physical layer

- FSK, carrier 466.206250 MHz, deviation ±4500 Hz, 1200 bps, no Gaussian shaping.
- **Bit polarity matters.** The station silently ignores inverted frames.

## Network layer

- POCSAG, RIC **25176**, function **3**, alphanumeric mode, standard batch, sync and idle words.

## Presentation layer

- Each character carries 6 bits through a custom lookup table.
- The 6-bit values are repacked into 4-bit nibbles, and the application layer addresses the
  nibbles.

## Application frames

| Type | Content |
|---|---|
| `0xF` | date/time + department list + listen interval |
| `0x0` | long forecast: 6 days, temperatures in BCD offset by +40, 5 icons/day, rain probability as a 15-level enum |
| `0x4` | short forecast (4 days, seen only for dept 75; probably ignore) |
| `0xE` | detailed vigilance, also used as a wake-up frame |

- **Checksums:** sum the nibbles over the defined span into a `uint8_t` **initialised to 7**,
  let it overflow naturally, then truncate to one or two nibbles depending on the field. There
  are three variants.
- **BCD date quirk:** hours 10–19 take a digit from the tens-of-minutes field.

## Timing

- The station listens for about 4 minutes at 00:00, 06:00, 12:00 and 18:00, plus short windows
  on minutes divisible by 10.
- Follow protocol.md §Temporalité exactly. A missed window means 6 hours of stale display.
- Send each frame several times, within the limits in [regulatory.md](regulatory.md).

## RadioLib POCSAG layer (open)

`PagerClient::transmit()` has a binary overload but still applies its own BCD/ASCII encoding.
Decide from the RadioLib source whether it can carry the 6-bit payload unchanged, or whether the
bitstream must be built by hand and sent with `transmitDirect()`. Record the decision here.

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
| `0x4` | short forecast (4 days, no rain, seen only for dept 75). Fallback for our station |
| `0xE` | detailed vigilance, also used as a wake-up frame |

- **Checksums:** sum the nibbles over the defined span into a `uint8_t` **initialised to 7**,
  let it overflow naturally, then truncate to one or two nibbles depending on the field. There
  are three variants.
- **BCD date quirk:** hours 10–19 take a digit from the tens-of-minutes field.

## Timing

- The station listens for about 4 minutes at 00:00, 06:00, 12:00 and 18:00, plus short windows
  on minutes divisible by 10.
- Follow protocol.md §Temporalité exactly. A missed window means 6 hours of stale display.
- We send `0xE`, `0xF` and `0x0` once each, starting at H + 1 min. Repeats would need a new approval, see
  [regulatory.md](regulatory.md).

## Upstream implementation notes (CelebWeather @ 970b845, read 2026-12-20)

Facts from `src/encoder.cpp` and `src/pocsag.cpp` that the upstream doc does not state. The
upstream code is known to drive real stations, so where code and doc disagree, the code is the
better oracle.

- **The 6-bit values become ordinary 7-bit ASCII characters.** The POCSAG layer is standard
  alphanumeric: 7-bit characters LSB-first, 20 data bits per message codeword, BCH(31,21) and
  even parity. There is no custom bit layer below the character table.
- **Polarity:** upstream builds a normal POCSAG byte stream and inverts every byte (`~b`)
  before it goes into the RFM69 FIFO. In SX1231 FSK packet mode a `1` is `f0 + Fdev`, so
  after the inversion a POCSAG `1` is sent on the low tone. That matches the POCSAG convention
  and RadioLib's `PagerClient` default (`invert = false`).
- **Preamble:** 104 bytes of `0xAA` (832 bits), more than the 576 the standard requires. The
  address codeword sits in frame 0 because `25176 & 7 == 0`.
- **The last nibble is dropped.** Upstream sends `floor(nibbles * 4 / 6)` characters, so a
  frame whose bit count is not a multiple of 6 loses its trailing nibble: `0xD` in `0xF`
  (22 nibbles, 14 chars), `0xB` in `0x0` (130 nibbles, 86 chars) and `0xB` in `0xE`. The
  stations accept this. Default: reproduce it byte for byte.
- **`0x0` is two concatenated parts:** the 6-nibble header (4 characters) and then the 124-nibble
  forecast body. The department is 8-bit binary in `0x0` and 7-bit binary in `0xF`.
- **`0xF` checksum:** upstream sums from nibble 9, the doc says from nibble 12. Nibbles 9–11
  are always 0, so the result is the same.
- **`0xF` time rounding:** upstream adds one minute when seconds > 30, but rolls over only the
  hour, not the date. At 23:59:31 the date is wrong. Do the rounding on `time_t` instead.
- **Deviation:** the upstream doc says 4 kHz, but the code uses `round(4500 / 61.035) = 74`
  → 4517 Hz. Use 4500 Hz.
- **Rain level `0xE`:** the doc says 98 %, the code comment says 99 %. Encoding is the same.

## Target station: WD-9520F

- Department **31**, a single department in the `0xF` list, listen interval 12.
- No advanced vigilance: `0xE` is sent only as the wake-up frame (N = 0). Storm alerts go
  through the `0x0` alert bits (AVIS DE TEMPETE). The M windows (minutes divisible by 10)
  are not used, so each cycle is only the H sequence: `0xE` → `0xF` → `0x0`.
- It shows 4 days (today + 3).

### Where we differ from CelebWeather

CelebWeather's `src/status.cpp` contains frames recorded from the original network on 11 August
2023 (`replayFrames`). They disagree with its encoder on two points, and we follow the network:

- **Temperature order: high first**, in all 7 recorded day groups (e.g. 28/18, 26/19). Upstream's
  code and doc send the low one first. One-line setting: `kTemperatureOrder` in `frames.h`. To be
  confirmed on the station, status.md Q13.
- **Evening icon: night set**, in all 7 groups. Upstream uses the day set.

Some recorded time frames have a wrong checksum (e.g. `lK&$5Z`), so don't use them as references.

### Weather data

- Request **plain hourly** values from Open-Meteo: `temperature_2m`,
  `precipitation_probability`, `weather_code`, **seven days** (`forecast_days=7`),
  `timezone=Europe/Paris`. The frame needs six full days, and data fetched before midnight for the
  00:00 transmission starts counting on the next day.
- Every day has 24 labelled hours. Open-Meteo applies one UTC offset to the whole response, so just
  before a DST change the days after it are labelled one hour off. Known and accepted.
- Map a JSON `null` to the `HourlySample` defaults (missing), never to 0.
- Don't use `temporal_resolution=hourly_6`: its min/max temperatures cover the six hours *before*
  the timestamp (measured at three locations on 2026-12-24), so today's first slot would hold
  yesterday evening.
- Slots are local 00–06, 06–12, 12–18 and 18–24. The icon is the code at 03, 09, 15 and 21 h. The
  whole-day icon is the highest of the four WMO codes, which is upstream's heuristic and not a
  strict severity order.
- A forecast is only encoded on its first day (`StaleForecast` otherwise), so the firmware must
  hold data starting on the new day before the 00:00 transmission.

### Storm alerts

From `https://public-api.meteofrance.fr/public/DPVigilance/v1/cartevigilance/encours`, with the key in the
`apikey` header. Written from the official format description. **Not checked against a real answer yet.**

- `product.periods[].timelaps.domain_ids[]` holds one element per department (`domain_id`), for today and
  tomorrow. We read them one at a time, because the whole document is too big for comfort.
- Only `phenomenon_id` 1 (wind) and 3 (thunderstorms) count, at colour 3 (orange) or 4 (red).
- `timelaps_items[]` gives the times, in UTC. The alert bits are set if a period overlaps the 6 hours after
  the transmission. An orange warning without usable times counts for 24 hours.
- Corsica is probably `2A` and `2B` there, which we don't handle: department 20 gets no alert.

### Frame type for a 4-day station (open, verified at milestone 5)

It is unknown whether a 4-day station accepts `0x0` (6 days) or needs `0x4`. Upstream
observed `0x4` only for department 75, and the same recording has a `0x0` for department 51.
That suggests the network picked the frame by department, not by station model. If so, every station decodes `0x0` and a 4-day one simply
shows the first 4 days. Plan: the encoder supports both (`0x4` is `0x0` with 4 icon groups
and no rain block). Bring-up tries `0x0` first, which upstream has proven, and falls back to
`0x4` only if the forecast never appears after a cold start. The cold-start sequence takes
about 2 minutes, so each attempt is cheap.

### Frame sizes and airtime (1200 bps, 832-bit preamble, 68 bytes per batch)

| Frame | Chars | Batches | Bytes | Airtime |
|---|---|---|---|---|
| `0xF` | 14 | 1 | 172 | 1.15 s |
| `0xE` (N = 0 or 1) | 4–6 | 1 | 172 | 1.15 s |
| `0x0` | 86 | 3 (31 data words fill 2 batches exactly; upstream appends an idle batch) | 308 | 2.05 s |
| `0x4` | 44 | 2 | 240 | 1.6 s |

## RadioLib POCSAG layer (decided 2026-12-20)

**Neither `PagerClient::transmit()` nor a bit-banged `transmitDirect()`.** Build the whole
POCSAG byte stream (preamble, batches, BCH, polarity) in `lib/starmeteo/`, host-tested. Then
stream it through the RFM69 FIFO in packet mode, so the radio's bit-rate generator clocks
every bit.

Reasons, from RadioLib 8.0.0 `src/protocols/Pager/Pager.cpp`:

- The data path would actually work: in `RADIOLIB_PAGER_ASCII` mode the binary overload is plain 7-bit
  LSB-first packing with no transformation, the same as upstream.
- The modulation path does not suit this design. `PagerClient::write()` sends each bit by
  rewriting the three FRF registers over SPI (`transmitDirect(frf)`) and busy-waiting on
  `micros()`. On the single-core C6 with Wi-Fi running, any preemption stretches a bit, and
  each FRF write re-settles the PLL. A 2 s `0x0` frame blocks the CPU the whole time.
- Its preamble is 576 bits instead of upstream's 832, and the encoder would sit outside the
  host-tested library.

RadioLib still handles the radio driver itself: init, `setFrequency`, `setBitRate`,
`setFrequencyDeviation`, `setDataShaping(NONE)`, `setEncoding(NRZ)`, `setPreambleLength(0)`,
sync word off, and `setOutputPower(-18)`. For streaming: fixed length 0 (unlimited) is not
reachable through `fixedPacketLengthMode()`, which caps at 64. Either refill the FIFO through
DIO1 (`setFifoEmptyAction` + `fifoAdd`), or poll `IRQFLAGS2` over SPI as upstream does. Decide
in milestone 3. `PagerClient` serves as the independent implementation in the step-2 cross-check.

## Outdoor sensor (868 MHz)

Separate from the forecast. The station looks for it first at start-up, and it is unknown whether it
listens for the forecast without it. CelebWeather's timing table waits for its temperature.

- Protocol: La Crosse "IT+", one reading every 4 s (sister manuals). Source for the format: rtl_433
  `src/devices/lacrosse_tx35.c`, which names StarMeteo sensors.
- There are two types. La Crosse lists the WD9520 as compatible with the
  [TX35DTH-IT+](https://lacrossetechnology.fr/P-18-A1-WSTX35DTH-IT.html) (868 MHz, sold out), so it
  expects the TX35 type. The first session sent both in turn.
  Since then the simulator sends only TX35 packets, at 868.30 MHz every 4 s, and at 868.26 and
  868.34 MHz every 8 s. Measured on [recordings of real sensors](https://github.com/merbanan/rtl_433_tests/tree/master/tests/lacrosse/tx29-it_tx35dth-it):

  | | TX29 | TX35 |
  |---|---|---|
  | Bit rate | 17.241 kbps | 9.579 kbps |
  | Deviation | 60 kHz (3 packets) | 20 kHz (1 packet) |
  | Centre, including the recorder's own error | 868.19-868.20 MHz | 868.23 MHz |
  | Bit 1 | high tone | high tone |

  Other projects receive both at 868.30 MHz, and [one user](https://forum.fhem.de/index.php?topic=38945.0)
  needed 868.31. The recorder was probably off by 70 to 100 kHz, so trust 868.30 more than the table.
- Frame: preamble `0xAA`, sync `0x2DD4`, nibble 9, 6-bit id, new-battery bit, unused bit, temperature
  as 3 BCD digits (tenths, offset +40), weak-battery bit, 7-bit humidity (`0x6A` = none), CRC-8
  (polynomial `0x31`, initial value 0) over the 4 bytes before it. Example: `92 84 48 6A EC`.
- Encoder: `lib/starmeteo/src/outdoor_sensor.h`, tested against the recorded packets. The simulator
  sets the new-battery bit. That it helps pairing is an assumption. It sends 3 preamble bytes, as
  LaCrosseITPlusReader does, and a spare byte after the checksum.

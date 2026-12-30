# Validation strategy

The station is a poor oracle: it listens for 4 minutes every 6 hours and reports nothing. Test
from the inside out and do not skip ahead to step 5. Step 6 sends nothing, so it doesn't depend on it.

1. **Host unit tests.** `pio test -e native`. No hardware involved. **Passing since 2026-12-24.**
   - `test_encoder`: the rules in protocol.md, with expected values worked out by hand.
   - `test_captured`: re-encodes real network frames.
   - `test_golden`: byte-for-byte comparison with CelebWeather's own encoder.
   - `test_relay`: schedule over a whole year with both clock changes, sequences, settings, button.
   - `test_weather_api`, in `native_weather`: a real Open-Meteo answer, and Météo-France answers written from
     the official description.
2. **POCSAG cross-check.** `pio test -e native_radiolib`. **Passing since 2026-12-24.** RadioLib's
   `PagerClient` produces the same bits as ours and decodes ours, for every frame we send and
   every message length from 1 to 91. Two expected differences: preamble length, and a final idle
   batch when the message exactly fills the previous one. RadioLib's decoder ignores BCH and
   parity, so only the encoder comparison and the golden vectors cover those.
3. **Radio driver.** **Passing since 2026-12-24.**
   - `test_pager_radio`, in `native_radiolib`: the driver against a simulated RFM69, with faults.
   - Sensor packets, amplifiers off (2026-12-27): 9.6 ms as polled every ms, for 9.2 ms calculated,
     2.00 s apart.
   - On the board, firmware `station_test`, serial commands `check`, `arm dry` and `failsafe`. The amplifiers
     stay off. Frames last 1148.3 ms (172 bytes) and 2055.1 ms (308 bytes), 1.6 to 1.8 ms more than
     calculated.
   - This proves the timing and the FIFO feeding, not the emitted signal.
4. **RF loopback. Skipped (decided 2026-12-24)**, kept as a fallback. The bench receiver runs
   another program that must not be overwritten. The step adds less than first thought: the bytes of
   `0xF`, `0x0` and `0xE` and the signal settings are the same as CelebWeather's, which drives real
   stations. What stays unchecked until the station answers: carrier frequency error, deviation and
   the last byte on air. The original plan: tune the bench receiver (ESP32 + RFM69HW 868) to
   466.206 MHz in continuous/direct mode and decode what the transmitter actually emits. This
   validates carrier frequency, deviation and **bit polarity** independently of the La Crosse
   layer.
   - The bench receiver has only DIO0 wired (GPIO3). **Option B is chosen** (no rewiring).
     Both options are kept here for reference:
     - **A. Direct RX.** Wire DIO1 (DCLK, drives the interrupt) and DIO2 (DATA). RadioLib
       `RF69::directMode()` maps both, and `PagerClient::startReceive()` then decodes POCSAG
       with RadioLib's own decoder, independent of ours. Costs two extra wires.
     - **B. Packet-mode RX, no rewiring.** Sync word = inverted POCSAG frame sync `0x832DEA27`, fixed
       length 0 (unlimited), FIFO polled over SPI. DIO0 can signal SyncAddress, or IRQFLAGS1
       can be polled. The radio's own clock recovery gives a binary polarity test. The receiver
       outputs the bytes the transmitter's FIFO was given, and those are inverted on purpose, so
       a match on `0x832DEA27` (`~0x7CD215D8`) means **correct** polarity and a match only on
       `0x7CD215D8` means the polarity is wrong. The host decoder must invert the dump first.
       RegFei reads the TX/RX frequency offset. The receiver dumps raw bytes over serial, and a
       host-side Python decoder (BCH, parity, 7-bit alpha) checks them independently of the C++
       encoder. RadioLib's `RF69::receive()` caps at 64 bytes, so the FIFO loop is our own
       code.
   - At 30 cm the receiver front end gets overloaded. Keep the modules at least 1 m apart, or
     use deliberately bad antennas on both ends.
5. **Station bring-up.** Agree on the number of attempts and the total airtime beforehand. If they
   fail, stop and measure the signal instead of sending more. First tests: soldered 433 MHz antenna
   (approved, see regulatory.md), away from windows, station about 1 m away. Use the WD-9520F start-up
   below, not CelebWeather's: it has no "Raz" setting.
   - Firmware `station_test`: `arm air long 2026-12-27 18:05:20` over serial (local time), then press
     BOOT, which sends `0xE`, `0xF` and `0x0`. `short` sends `0x4` instead of `0x0`, and `dry` keeps
     the amplifiers off. `check`, `failsafe` and `disarm` cancel the arming. The
     first two also stop the simulated sensor, as does any radio error.
   - The forecast is made up, see `src/station_test/test_forecast.h`. `arm` prints it.
   - When to press: once the outdoor temperature shows and the single dot has blinked 10 times
     (CelebWeather `doc/startup.md`).
   - **WD-9520F start-up**, from the [WD 9520 manual](https://www.manualslib.fr/manual/875767/La-Crosse-Technology-Wd-9520.html)
     and those of its sister models (WD-9530, 9541, 9542 on lacrossetechnology.fr):
     - It has no "Raz" setting. To reset it, take the batteries out for at least 3 minutes.
     - Batteries in the sensor first, then in the station within 2 minutes.
     - **Touch no key** until the time shows. SET is only for choosing the department afterwards.
     - 75 is the default department. Others can only be chosen once the station has received data.
     - The reception symbol blinks while it searches and is steady between two receptions.
     - After the batteries go in, all segments show briefly, then `0:00`, and `--` for the rest. If
       this doesn't show within 60 s, batteries out for 3 minutes and start again.
     - The same area shows the date, the indoor temperature or the seconds, chosen with a key. So the
       indoor temperature may be hidden without anything being wrong.
   - **Without the outdoor sensor** the station seems to stay stuck searching for it. `sensor air`
     makes our board play the sensor for 20 minutes, `sensor dry` does it with the amplifiers off, and
     `sensor stop` ends it. The screen should show 23.4 °C (868.30 MHz), 12.3 °C (868.26 MHz) or
     31.6 °C (868.34 MHz). This uses no attempt. Procedure:
     1. Station batteries out for at least 3 minutes. Station right next to the antenna.
     2. Start `sensor air` and keep the serial port open: opening it reboots the board.
     3. Batteries in, touch no key, wait up to 5 minutes for the temperature.
     4. If it shows, `arm air long`, then BOOT about 10 s after the reception symbol starts blinking.
     5. If it doesn't, one retry with the board against the station, then stop.
6. **Operational firmware.** `esp32c6`, amplifiers off. Tested on the board on 2026-12-27, the failures with
   a private copy that had extra serial commands:
   - Setup from a phone, clock, forecast, status page, saving refused outside setup mode.
   - Sequence during a download: no frame cut short, longest gap between two polls 4.2 ms (limit 313 ms).
   - Refused: self-signed, expired and wrong-host certificates, HTTP 404, invalid Météo-France key (401 from
     the real server). Unknown host and silent server: given up after 10 s. The previous forecast stays.
   - Crash in the middle of a scheduled sequence: not repeated after the restart.
   - Forecast that arrives 20 s after the planned time: complete sequence at once. No forecast: time only,
     after 60 s.
   - Wi-Fi lost, and wrong password then corrected: reconnected by itself, within a minute or so.
   - Not tested: a real Météo-France answer with a valid key, a chunked answer.
   - The forecast on the status page matches open-meteo.com, and the LED is off (checked by the user).
   - 24-hour run, from 2026-12-27 22:26 on a wall charger: no restart, 4 complete sequences out of 4, started
     within 1 s of the planned time (worked out from the time they ended), 24 hourly downloads out of 24, no
     error. Free memory went from 268 to 266 KB, lowest 211 KB.
   - Power cut, just before that run: settings kept, clock and forecast back in less than 30 s, nothing sent.

An RTL-SDR (~30 €) would turn step 4 into a direct measurement and expose the crystal offset.
We don't have one. It is the first thing to get if the station shows nothing.

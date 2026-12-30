# Validation strategy

The station is a poor oracle: it listens for 4 minutes every 6 hours and reports nothing. Test
from the inside out and do not skip ahead to step 5.

1. **Host unit tests.** `pio test -e native`. No hardware involved. **Passing since 2026-12-24.**
   - `test_encoder`: the rules in protocol.md, with expected values worked out by hand.
   - `test_captured`: re-encodes real network frames.
   - `test_golden`: byte-for-byte comparison with CelebWeather's own encoder.
2. **POCSAG cross-check.** `pio test -e native_radiolib`. **Passing since 2026-12-24.** RadioLib's
   `PagerClient` produces the same bits as ours and decodes ours, for every frame we send and
   every message length from 1 to 91. Two expected differences: preamble length, and a final idle
   batch when the message exactly fills the previous one. RadioLib's decoder ignores BCH and
   parity, so only the encoder comparison and the golden vectors cover those.
3. **Radio driver.** **Passing since 2026-12-24.**
   - `test_pager_radio`, in `native_radiolib`: the driver against a simulated RFM69, with faults.
   - On the board, firmware `esp32c6`, serial commands `check`, `dry` and `failsafe`. The amplifiers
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
   fail, stop and measure the signal instead of sending more. First tests: transmitter antenna removed
   or replaced by a wire of 2 to 3 cm, station about 1 m away. Follow the cold-start sequence in
   protocol.md §Temporalité: batteries in the outdoor sensor, then in the station, long-press Set,
   then force a refresh about 50 s later.

An RTL-SDR (~30 €) would turn step 4 into a direct measurement and expose the crystal offset.
We don't have one. It is the first thing to get if the station shows nothing.

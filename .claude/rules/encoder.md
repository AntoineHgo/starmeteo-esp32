---
paths:
  - "lib/starmeteo/**"
  - "test/**"
---

# Encoder rules

- `lib/starmeteo/` is plain C++17 with no dependencies: no `Arduino.h`, SPI, Wi-Fi or network
  headers. It must build and pass tests under `pio test -e native`.
- Read `specs/protocol.md` and the upstream CelebWeather `doc/protocol.md` before changing
  encoding logic. Every table, checksum or quirk gets a Unity test built from a worked example
  in the upstream spec.
- Run `pio test -e native` after every change here.

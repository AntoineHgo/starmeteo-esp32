---
paths:
  - "src/**"
  - "include/**"
  - "platformio.ini"
---

# Firmware rules

- Firmware calls into `lib/starmeteo/` and must not contain protocol logic itself. Keep radio,
  Wi-Fi and scheduling code separate from encoding.
- Radio code follows `specs/regulatory.md`: minimum TX power, no continuous transmission. Any
  change that increases radiated power needs the user's approval first.
- Pin choices follow the constraints in `specs/hardware.md`. Record any new mapping there.
- Toolchain and radio register settings: `specs/toolchain.md`.

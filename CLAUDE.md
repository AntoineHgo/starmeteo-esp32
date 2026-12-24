# CLAUDE.md

ESP32-C6 + RFM69CW firmware that sends Open-Meteo forecasts to an orphaned La Crosse Star Météo
station using its POCSAG protocol.

## Project docs

Read the relevant file before working on a topic. Keep these files current, not this one.

- `specs/status.md`: milestones and open questions. Read it at the start of a task.
- `specs/regulatory.md`: RF power and airtime limits
- `specs/protocol.md`: protocol notes and the pointer to the upstream spec
- `specs/hardware.md`: parts, pin constraints, chosen pinout
- `specs/toolchain.md`: PlatformIO platform, RadioLib, radio settings
- `specs/validation.md`: test ladder from host tests to the station
- `specs/starmeteo-agent-brief.md`: original kickoff brief, kept frozen for reference. When it
  disagrees with the other specs, the specs win.

## Commands

```sh
pio test -e native            # host unit tests for lib/starmeteo
pio run -e esp32c6            # build firmware
pio run -e esp32c6 -t upload  # flash
pio device monitor            # serial monitor
```

## Hard rules

- Never increase radiated power (PA level, antenna, duty cycle, repeats) without asking first.
  The frequency is not licence-free. See `specs/regulatory.md`.
- Protocol encoding lives only in `lib/starmeteo/`, as dependency-free C++17 tested on the host.
- Validate inside-out as described in `specs/validation.md`. The station only confirms what the
  other steps have already checked. If it shows nothing after the agreed attempts, stop and measure.
- CelebWeather is GPL-3.0. Any code derived from it must respect that licence.
- `main` is protected (GitHub ruleset + `.claude/hooks/guard-git.sh`). Work on a
  `<type>/<slug>` branch and merge through a PR. Never try to work around a block; ask the user.

## Working conventions

- The user is an experienced C++/Python developer. Skip beginner explanations, be direct about
  trade-offs, and say plainly when something is unknown.
- Challenge the user's prompt and ask questions to clear up ambiguities.
- Use plan mode to propose a plan for complex tasks. Get it approved before each milestone.
- Suggest creating and using agents and skills when that would help.
- Ask before invoking any agent.
- When an open question gets answered or a decision is made, record it in `specs/status.md` or
  the relevant spec.

---
name: commit
description: Commit the working-tree changes as one or more Conventional Commits. Use when the user asks to commit (or types /commit). Never commit on your own initiative.
argument-hint: "[optional hint: scope, intent, or which files]"
allowed-tools: Bash(git status:*), Bash(git diff:*), Bash(git log:*), Bash(git add:*), Bash(git commit:*), Bash(git switch:*), Bash(git branch:*), Bash(git rev-parse:*)
---

# Conventional commit

User hint (may be empty): $ARGUMENTS

## 1. Inspect

Run `git status`, `git diff`, `git diff --staged` and `git log --oneline -10` (to match the existing style).
If nothing has changed, say so and stop.

## 2. Check before staging

- Never stage secrets: Wi-Fi credentials, the Météo-France API key, `.env`, `secrets.h`,
  `credentials.*`, `CLAUDE.local.md`, `.claude/settings.local.json`. If one appears, stop and
  tell the user. Suggest adding it to `.gitignore`.
- Never stage build output (`.pio/`, `.vscode/` artefacts).
- If `lib/starmeteo/` or `test/` changed, run `pio test -e native` first. Don't commit if it fails
  unless the user says to.
- If the diff raises TX power, changes the PA mode or the antenna, or adds airtime (see
  `specs/regulatory.md`), mention it in your reply. The commit body must state it explicitly.

## 3. Branch

If the current branch is `main` and the user didn't say to commit on `main`, create a branch
first: `git switch -c <type>/<short-kebab-slug>`.

## 4. Split

Put each logical change in its own commit. Don't mix a refactor with a feature, or
docs with code. Stage files explicitly by path (`git add <paths>`), never with `git add -A` or
`git add .`.

## 5. Message format

```
<type>(<scope>)!: <description>

<body>

<footers>
```

- **type**, one of:
  - `feat` new behaviour
  - `fix` bug fix
  - `docs` docs/specs only
  - `refactor` no behaviour change
  - `perf`
  - `test`
  - `build` (platformio.ini, deps)
  - `ci`
  - `chore` (tooling, agent config)
  - `revert`
  - `style`
- **scope**: optional, lowercase. Project scopes:
  - `encoder` (lib/starmeteo)
  - `radio`
  - `wifi`
  - `sched` (NTP/cadence)
  - `fetch` (Open-Meteo/vigilance)
  - `portal`
  - `mqtt`
  - `specs`
  - `claude` (CLAUDE.md, .claude/)
  - `deps`
- **description**: imperative mood, lowercase first letter, no trailing period, ≤ 72 chars for
  the whole header.
- **`!`** plus a `BREAKING CHANGE: <what and how to migrate>` footer for incompatible changes
  (frame format, config schema, pinout).
- **body**: optional. Explain *why*, not what the diff already shows. Wrap at 72 columns.
- **footers**: `Refs: <issue>`, `BREAKING CHANGE: ...`, and any attribution trailer the session
  requires (e.g. `Co-Authored-By:`).

Pass the message with a heredoc so the formatting survives:

```sh
git commit -F - <<'EOF'
feat(encoder): add 6-bit character table

The station uses a custom table, not ASCII; values from protocol.md §Présentation.

Co-Authored-By: ...
EOF
```

## 6. Report

Show `git log --oneline` for the new commits and the branch name. Don't push unless asked.

#!/usr/bin/env bash
# PreToolUse hook (Bash): blocks git operations that could damage main or history.
# Server-side protection is the GitHub "protect-main" ruleset; this is the local,
# agent-side layer. Matching is textual over the whole command, so a commit
# message that quotes a blocked command can trigger a false positive.
set -euo pipefail

input=$(cat)
cmd=$(jq -r '.tool_input.command // empty' <<<"$input")
cwd=$(jq -r '.cwd // empty' <<<"$input")

# Fast path: nothing git-related.
grep -qE '(^|[^[:alnum:]_-])git([[:space:]]|$)' <<<"$cmd" || exit 0

branch=$(git -C "${cwd:-.}" branch --show-current 2>/dev/null || true)

deny() {
  jq -n --arg r "$1" '{hookSpecificOutput: {hookEventName: "PreToolUse",
    permissionDecision: "deny", permissionDecisionReason: $r}}'
  exit 0
}

has() { grep -qE "$1" <<<"$cmd"; }

PROTECTED='(main|master)'

if [[ "$branch" =~ ^(main|master)$ ]]; then
  has 'git[[:space:]].*commit([[:space:]]|$)' &&
    deny "Blocked: committing on '$branch'. Create a branch first (git switch -c <type>/<slug>)."
  has 'git[[:space:]].*push([[:space:]]|$)' &&
    deny "Blocked: pushing while on '$branch'. Switch to a feature branch and open a PR."
fi

has 'git[[:space:]].*push[[:space:]].*([[:space:]]|:|/)'"$PROTECTED"'([[:space:]]|$)' &&
  deny "Blocked: pushing to main. main only changes through a merged PR."

has 'git[[:space:]].*push.*[[:space:]](--force|-[[:alpha:]]*f|\+[^[:space:]])' &&
  deny "Blocked: force push. Rewriting pushed history needs the user to do it by hand."

has 'git[[:space:]].*--no-verify' &&
  deny "Blocked: --no-verify skips git hooks."

has 'git[[:space:]].*reset[[:space:]].*--hard' &&
  deny "Blocked: git reset --hard discards work. Ask the user, or use git stash."

has 'git[[:space:]].*branch[[:space:]].*(-D|-d|--delete)([[:space:]].*)?[[:space:]]'"$PROTECTED"'([[:space:]]|$)' &&
  deny "Blocked: deleting the main branch."

exit 0

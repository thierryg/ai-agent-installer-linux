#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# End-to-end tests of aamctl on an invented home directory. Usage: test_cli.sh AAMCTL
# shellcheck disable=SC2016  # the inner shells expand the variables
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/../.." || exit 1
AAMCTL="$(realpath "${1:?path of aamctl}")"
export AAMCTL AAM_DATA_DIR="$PWD"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
export HOME="$TMP/home" XDG_RUNTIME_DIR="$TMP"
unset XDG_CONFIG_HOME XDG_DATA_HOME XDG_CACHE_HOME AAM_PASSPHRASE AAM_DEBUG DBUS_SESSION_BUS_ADDRESS
export PATH="$HOME/.local/bin:/usr/bin:/bin"
python3 tools/demo_home.py "$HOME" || exit 1
REPO="$HOME/projects/weather-api"
cd "$TMP" || exit 1
FAILED=0

# has NAME EXIT-CODE PATTERN ARGUMENTS...: runs aamctl, checks the code and the output.
has() {
    local name="$1" code="$2" pattern="$3" actual; shift 3
    "$AAMCTL" "$@" >"$TMP/out" 2>&1; actual=$?
    if [[ "$actual" == "$code" ]] && { [[ -z "$pattern" ]] || grep -qE -- "$pattern" "$TMP/out"; }; then echo "PASS $name"; else
        echo "FAIL $name (exit $actual, expected $code and /$pattern/)"; tail -15 "$TMP/out" | sed 's/^/     /'; FAILED=1; fi
}
check() { local name="$1"; shift; if "$@" >"$TMP/out" 2>&1; then echo "PASS $name"; else echo "FAIL $name"; tail -15 "$TMP/out" | sed 's/^/     /'; FAILED=1; fi; }

has "help" 0 "Usage: aamctl" --help
has "version" 0 "[0-9]+\.[0-9]+\.[0-9]+" --version
has "unknown command" 2 "" nonsense
has "external agents are listed" 0 "claude-code +2\.1\.357 +external" list
has "whole catalog" 0 "Mistral Vibe" list --all
has "unknown product" 2 "Unknown product" install nonsense
has "external agent is not removed" 1 "was not installed by this application" uninstall codex
check "external agent still there" test -x "$HOME/.local/bin/codex"
has "first scan" 0 "first scan" scan
rm "$HOME/.local/bin/gemini"
has "manual removal is detected" 0 "  - agent Gemini CLI" scan
check "scan is valid JSON" bash -c '"$AAMCTL" scan --json 2>/dev/null | python3 -m json.tool'
has "health check" 0 "Claude Code +start +Version 2\.1\.357" check
has "health check of a repository" 0 "weather-api" check "$REPO"

has "session search" 0 "retry with backoff" sessions list retry backoff
has "agent filter" 0 " codex " sessions list --agent codex
has "invalid date" 2 "Invalid --from" sessions list --from yesterday
has "CSV" 0 "," sessions list --csv
for key in agent model directory day effort; do has "statistics by $key" 0 "[0-9]" sessions stats --by "$key"; done
has "invalid grouping" 2 "Unknown --by" sessions stats --by color
ID="$("$AAMCTL" sessions list retry backoff --agent claude-code --no-refresh 2>/dev/null | head -1 | cut -d' ' -f1)"
has "session as Markdown" 0 "retry with backoff" sessions show "$ID"
check "session is valid JSON" bash -c '"$AAMCTL" sessions show "$0" --json 2>/dev/null | python3 -m json.tool' "$ID"
has "resume command, short ID" 0 "--resume '?$ID" sessions resume "${ID:0:12}" --print
has "resume in a copy" 0 "--fork-session" sessions resume "$ID" --fork --print
has "unknown session" 1 "not-found" sessions show zzzz
has "session is really resumed" 0 "2\.1\.357" sessions resume "$ID"

has "repository scan" 0 "readiness: [0-9]+/100" repository scan "$REPO"
has "setup shows a plan" 0 "Nothing was written" repository setup "$REPO"
check "nothing was written" test ! -e "$REPO/.aam"
has "setup" 0 "" repository setup "$REPO" --yes
check "Git hooks are active" bash -c 'git -C "$0" config core.hooksPath | grep -q aam' "$REPO"
printf 'key = "%s%s"\n' "AKIA" "IOSFODNN7EXAMPLA" > "$REPO/leak.py"
check "a commit with a credential is refused" bash -c 'cd "$0" && git add leak.py && ! git -c user.name=t -c user.email=t@example.com commit -qm "feat: x"' "$REPO"
has "hooks are deployed on a clone" 0 "" repository deploy-hooks "$REPO"

for format in zip tar.gz; do
    has "export $format" 0 "files exported to" export "$TMP" --format "$format" --sessions
    archive="$(find "$TMP" -maxdepth 1 -name "ai-agents-*.$format")"
    check "name of the $format holds the date" bash -c '[[ "$0" =~ -[0-9]{8}-[0-9]{6}\. ]]' "$archive"
    has "import preview of the $format" 0 "Nothing was written" import "$archive"
    rm -f "$HOME/.claude/CLAUDE.md"
    has "import of the $format" 0 "written" import "$archive" --yes
    check "content is back" grep -q "Answer briefly" "$HOME/.claude/CLAUDE.md"
done
AAM_PASSPHRASE=secret has "encrypted export" 0 "exported" export "$TMP/locked.zip"
has "encrypted import without the password" 1 "." import "$TMP/locked.zip"
AAM_PASSPHRASE=secret has "encrypted import" 0 "Nothing was written" import "$TMP/locked.zip"
has "unsupported format" 2 "." export "$TMP/x.rar"
has "unknown announcement" 2 "sound, notification" announce trumpet
mkdir -p "$TMP/tools"; printf '#!/bin/sh\nprintf "%%s\\n" "$@" > "%s/notice"\n' "$TMP" > "$TMP/tools/notify-send"; chmod +x "$TMP/tools/notify-send"
check "a hook notifies without waiting nor printing" bash -c 'out="$(echo "{\"session_id\":\"s1\",\"cwd\":\"/w/shop\",\"last_assistant_message\":\"All tests pass.\"}" | PATH="$0/tools:$PATH" "$AAMCTL" announce notification --agent codex)" && [[ -z "$out" ]] && for _ in {1..50}; do grep -qs "All tests pass" "$0/notice" && exit 0; sleep 0.1; done; exit 1' "$TMP"
has "audit journal" 0 "export +success" audit

mkdir -p "$HOME/.config/ai-agent-manager"
echo '{"blockedProducts": ["codex"], "allowSessionExport": false}' > "$HOME/.config/ai-agent-manager/policy.json"
has "policy blocks a product" 1 "policy" install codex
has "policy blocks the export of sessions" 1 "policy" export "$TMP/s.zip" --sessions
echo '{"blockedProduct": []}' > "$HOME/.config/ai-agent-manager/policy.json"
has "a typing mistake in the policy stops the program" 1 "blockedProduct" list
exit "$FAILED"

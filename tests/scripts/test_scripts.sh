#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Tests of the shell scripts, in a temporary home directory. Needs a built release in $1.
# shellcheck disable=SC2016  # the inner shells expand the variables
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/../.." || exit 1
BUILD="${1:-build}"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
FAILED=0
check() { # NAME COMMAND...
    local name="$1"; shift
    if "$@" >"$TMP/out" 2>&1; then echo "PASS $name"; else echo "FAIL $name"; sed 's/^/     /' "$TMP/out" | tail -20; FAILED=1; fi
}
refuse() { local name="$1"; shift; check "$name" bash -c '! "$@"' _ "$@"; }

# Distribution detection.
# shellcheck disable=SC2329  # Called through check().
family() { printf '%s\n' "$2" "${3:-}" > "$TMP/os"; OS_RELEASE="$TMP/os" bash -c 'source scripts/common.sh; detect_system; echo "$FAMILY"' | grep -qx "$1"; }
check "debian"  family debian "ID=debian"
check "ubuntu"  family debian "ID=ubuntu" "ID_LIKE=debian"
check "mint"    family debian "ID=linuxmint" 'ID_LIKE="ubuntu debian"'
check "fedora"  family redhat "ID=fedora"
check "rhel"    family redhat 'ID="rhel"' 'ID_LIKE="fedora"'
check "rocky"   family redhat 'ID="rocky"' 'ID_LIKE="rhel centos fedora"'
check "gentoo"  family gentoo "ID=gentoo"
check "unknown" family unknown "ID=arch"
refuse "unknown distribution has no package list" env OS_RELEASE="$TMP/os" scripts/deps.sh --print
refuse "unknown option" ./install.sh --nope

# Install, reinstall and uninstall in a separate home, twice.
export HOME="$TMP/home" XDG_CURRENT_DESKTOP=KDE
unset XDG_CONFIG_HOME XDG_DATA_HOME XDG_CACHE_HOME DISPLAY WAYLAND_DISPLAY
mkdir -p "$HOME/.local/share/applications" "$HOME/.claude" "$HOME/.config/autostart"
echo mine > "$HOME/.local/share/applications/other.desktop"
echo mine > "$HOME/.claude/CLAUDE.md"
(cd "$HOME" && find . | sort) > "$TMP/before"
check "dry run changes nothing" bash -c './install.sh --dry-run --yes --no-deps && cd "$HOME" && find . | sort | cmp - "$0"' "$TMP/before"
# Homebrew and others put their own linker first in PATH: it must not be used.
mkdir -p "$TMP/foreign"
for tool in ld pkg-config; do printf '#!/bin/sh\necho "foreign tool used" >&2\nexit 1\n' > "$TMP/foreign/$tool"; chmod +x "$TMP/foreign/$tool"; done
export PATH="$TMP/foreign:$PATH" LIBRARY_PATH="$TMP/foreign"
for round in 1 2; do
    check "install $round" ./install.sh --yes --no-deps --autostart --no-start --build-dir "$BUILD"
    check "program runs $round" "$HOME/.local/bin/aamctl" --version
    check "catalog is found $round" bash -c '"$HOME/.local/bin/aamctl" list --all | grep -q "Claude Code"'
    check "autostart $round" grep -q -- "--tray" "$HOME/.config/autostart/ai-agent-manager.desktop"
done
mkdir -p "$HOME/.local/share/ai-agent-manager" && echo "{}" > "$HOME/.local/share/ai-agent-manager/inventory.json"
check "uninstall keeps the data" bash -c './uninstall.sh --yes && test -e "$HOME/.local/share/ai-agent-manager/inventory.json"'
refuse "program removed" test -e "$HOME/.local/bin/aam"
refuse "autostart removed" test -e "$HOME/.config/autostart/ai-agent-manager.desktop"
check "uninstall twice" ./uninstall.sh --yes
check "purge" ./uninstall.sh --yes --purge
rm -rf "$HOME/.cache/fontconfig" # Shared by every application: the uninstaller leaves it.
check "nothing is left, nothing else is lost" bash -c 'cd "$HOME" && find . \( -path ./.local/bin -o -path ./.local/share/man -o -path ./.local/share/man/man1 -o -path ./.local/share/icons -o -path "./.local/share/icons/*" -o -path ./.local/libexec -o -path ./.cache \) -type d -empty -delete; find . -depth -type d -empty -path "./.local/*" ! -path ./.local/share/applications -delete; find . | sort | diff "$0" -' "$TMP/before"

# A damaged manifest never leads outside the prefix.
mkdir -p "$HOME/.local/share/ai-agent-manager"
printf 'scope user\nfile %s\nfile %s\n' "$HOME/.claude/CLAUDE.md" "$HOME/.local/share/../../.claude/CLAUDE.md" > "$HOME/.local/share/ai-agent-manager/install-manifest.txt"
check "hostile manifest" ./uninstall.sh --yes
check "foreign file kept" grep -q mine "$HOME/.claude/CLAUDE.md"
exit "$FAILED"

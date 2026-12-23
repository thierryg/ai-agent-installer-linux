#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Undo what install.sh did.
#
# Usage: ./uninstall.sh [options]
#   --user            remove the installation of the current user (default)
#   --system          remove the installation of every user
#   --agents          also uninstall the agents installed by the application
#   --purge           also delete its preferences, history, index and managed agents
#   --yes             ask nothing; keeps the data unless --purge is given
#   --dry-run         show the actions without doing them
#   --help
#
# Never touched: the files of the agents themselves (~/.claude, ~/.codex, ...), the agents that
# were installed by other means, and the distribution packages.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")"
# shellcheck source=scripts/common.sh
source scripts/common.sh

SCOPE=user AGENTS="" PURGE=""
for option in "$@"; do
    case "$option" in
        --user) SCOPE=user ;;
        --system) SCOPE=system ;;
        --agents) AGENTS=y ;;
        --purge) PURGE=y ;;
        --yes|-y) ASSUME_YES=1 ;;
        --dry-run) DRY_RUN=1 ;;
        --help|-h) sed -n '3,15s/^# \{0,1\}//p' "$0"; exit 0 ;;
        *) die "Unknown option: $option (see --help)" ;;
    esac
done
[[ "$SCOPE" == system || "$(id -u)" -ne 0 ]] || die "Do not remove a user installation as root."
[[ -n "${HOME:-}" && "$HOME" == /* && "$HOME" != / ]] || die "HOME is not set correctly."

if [[ "$SCOPE" == system ]]; then PREFIX=/usr/local; else PREFIX="$HOME/.local"; fi
MANIFEST="$PREFIX/share/$APP_ID/install-manifest.txt"
CONFIG_HOME="${XDG_CONFIG_HOME:-$HOME/.config}"
DATA_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/$APP_ID"
STATE=("$CONFIG_HOME/$APP_ID" "${XDG_CACHE_HOME:-$HOME/.cache}/$APP_ID")

if [[ ! -r "$MANIFEST" ]]; then
    ok "Nothing to remove: no installation found in $PREFIX"
    [[ -n "$PURGE" ]] || exit 0
fi

# --- Agents installed by the application (needs aamctl, hence before the files) ------------
MANAGED=()
if [[ -r "$DATA_DIR/installs.json" ]] && command -v python3 >/dev/null; then
    mapfile -t MANAGED < <(python3 -I -c 'import json,sys; print("\n".join(json.load(open(sys.argv[1])).get("installs", {})))' "$DATA_DIR/installs.json" | sed '/^$/d')
fi
if [[ ${#MANAGED[@]} -gt 0 ]]; then
    if [[ -z "$PURGE$AGENTS" ]] && ask "Also uninstall the agents installed by $APP_NAME (${MANAGED[*]})?" n; then AGENTS=y; fi
    if [[ -n "$PURGE$AGENTS" && -x "$PREFIX/bin/aamctl" ]]; then
        for agent in "${MANAGED[@]}"; do
            run "$PREFIX/bin/aamctl" uninstall "$agent" || warn "Could not uninstall $agent"
        done
    fi
fi

# --- Running instance: only the program of this installation ------------------------------
for process in /proc/[0-9]*; do
    if [[ "$(readlink "$process/exe" 2>/dev/null)" == "$PREFIX/bin/aam" && -O "$process" ]]; then
        run kill "${process#/proc/}" || true
        ok "Stopped the running application"
    fi
done

# --- Files --------------------------------------------------------------------------------
if [[ -r "$MANIFEST" ]]; then
    step "Removing the files of $PREFIX"
    remove=(rm -f --)
    prune=(rmdir --ignore-fail-on-non-empty --)
    [[ "$SCOPE" == user ]] || { remove=(as_root "${remove[@]}"); prune=(as_root "${prune[@]}"); }
    [[ "$SCOPE" == system ]] || { remove=(run "${remove[@]}"); prune=(run "${prune[@]}"); }
    mapfile -t FILES < <(sed -n 's/^file //p' "$MANIFEST")
    KEPT=()
    for file in "${FILES[@]}"; do
        # A damaged manifest must never lead outside the expected directories.
        case "$file" in
            *"/../"*|*"/..") warn "Ignored: $file" ;;
            "$PREFIX"/*|/usr/share/polkit-1/actions/io.github.thierryg.*) KEPT+=("$file") ;;
            *) warn "Ignored: $file" ;;
        esac
    done
    [[ ${#KEPT[@]} -eq 0 ]] || "${remove[@]}" "${KEPT[@]}"
    # Directories that only this application uses, deepest first, and only when empty.
    mapfile -t DIRS < <(printf '%s\n' "${KEPT[@]}" | while read -r file; do
        directory="$(dirname "$file")"
        while [[ "$directory" == "$PREFIX/share/$APP_ID"* || "$directory" == "$PREFIX/libexec/$APP_ID"* ]]; do
            echo "$directory"; directory="$(dirname "$directory")"
        done
    done | sort -ru)
    for directory in "${DIRS[@]}"; do
        [[ ! -d "$directory" ]] || "${prune[@]}" "$directory"
    done
    ok "${#KEPT[@]} files removed"
fi

# --- Autostart ----------------------------------------------------------------------------
ENTRY="$CONFIG_HOME/autostart/$APP_ID.desktop"
if [[ -f "$ENTRY" ]]; then
    run rm -f -- "$ENTRY"
    ok "Autostart entry removed"
fi

# --- Data ---------------------------------------------------------------------------------
[[ ! -d "$DATA_DIR" ]] || STATE+=("$DATA_DIR")
PRESENT=()
for directory in "${STATE[@]}"; do [[ ! -d "$directory" ]] || PRESENT+=("$directory"); done
if [[ ${#PRESENT[@]} -gt 0 ]]; then
    if [[ -z "$PURGE" ]] && ask "Also delete the preferences, history and session index (${PRESENT[*]})?" n; then PURGE=y; fi
    if [[ -n "$PURGE" ]]; then
        run rm -rf -- "${PRESENT[@]}"
        ok "Application data deleted. API keys stay in the keyring: remove them with your password manager."
    else
        ok "Data kept: ${PRESENT[*]}"
    fi
fi
ok "$APP_NAME is uninstalled"

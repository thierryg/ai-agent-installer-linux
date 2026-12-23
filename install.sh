#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Guided installation of AI Agent Manager.
#
# Usage: ./install.sh [options]
#   --user            install for the current user, in ~/.local (default)
#   --system          install for every user, in /usr/local (asks the administrator password)
#   --autostart       start with the desktop session        --no-autostart
#   --start           start at the end of the installation  --no-start
#   --no-deps         do not install the missing packages
#   --build-dir DIR   build directory (default: build)
#   --yes             accept the default answers, ask nothing
#   --dry-run         show the actions without doing them
#   --help
#
# Every action is written in a manifest, which uninstall.sh uses to undo it.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")"
# shellcheck source=scripts/common.sh
source scripts/common.sh

SCOPE=user AUTOSTART="" START="" DEPS=1 BUILD_DIR=build
while [[ $# -gt 0 ]]; do
    case "$1" in
        --user) SCOPE=user ;;
        --system) SCOPE=system ;;
        --autostart) AUTOSTART=y ;;
        --no-autostart) AUTOSTART=n ;;
        --start) START=y ;;
        --no-start) START=n ;;
        --no-deps) DEPS=0 ;;
        --build-dir) BUILD_DIR="${2:?--build-dir needs a directory}"; shift ;;
        --yes|-y) ASSUME_YES=1 ;;
        --dry-run) DRY_RUN=1 ;;
        --help|-h) sed -n '3,17s/^# \{0,1\}//p' "$0"; exit 0 ;;
        *) die "Unknown option: $1 (see --help)" ;;
    esac
    shift
done
export ASSUME_YES DRY_RUN

[[ "$SCOPE" == system || "$(id -u)" -ne 0 ]] || die "Do not run a user installation as root. Use --system for every user."
[[ -n "${HOME:-}" && -d "$HOME" ]] || die "HOME is not set to a directory."

detect_system
step "$APP_NAME $(cat VERSION)"
ok "Distribution: $DISTRO_NAME (family: $FAMILY)"
ok "Desktop: $DESKTOP (${XDG_SESSION_TYPE:-unknown session})"

if [[ "$SCOPE" == system ]]; then PREFIX=/usr/local; else PREFIX="$HOME/.local"; fi
MANIFEST="$PREFIX/share/$APP_ID/install-manifest.txt"
CONFIG_HOME="${XDG_CONFIG_HOME:-$HOME/.config}"

# --- Dependencies --------------------------------------------------------------------------
if [[ "$DEPS" == 1 ]]; then
    scripts/deps.sh || die "The dependencies could not be installed."
fi
[[ "$DRY_RUN" == 1 ]] || find_compiler || die "GCC 12 or later is required."

# --- Build ---------------------------------------------------------------------------------
step "Building"
use_system_tools
GENERATOR=()
command -v ninja >/dev/null && GENERATOR=(-G Ninja)
run cmake -S . -B "$BUILD_DIR" "${GENERATOR[@]}" -DCMAKE_BUILD_TYPE=Release -DAAM_BUILD_TESTS=OFF -DCMAKE_INSTALL_PREFIX="$PREFIX"
run cmake --build "$BUILD_DIR" -j "$(nproc)"

# --- Files ---------------------------------------------------------------------------------
# The files are staged as the current user: root never runs the build system.
step "Installing in $PREFIX"
if [[ "$DRY_RUN" == 1 ]]; then
    echo "     would copy the program, its data, the menu entry and the manual pages"
else
    STAGE="$(mktemp -d)"
    trap 'rm -rf "$STAGE"' EXIT
    DESTDIR="$STAGE" cmake --install "$BUILD_DIR" >/dev/null
    [[ "$SCOPE" == user ]] || DESTDIR="$STAGE" cmake --install "$BUILD_DIR" --component polkit >/dev/null
    mkdir -p "$STAGE$(dirname "$MANIFEST")"
    {
        echo "# Files installed by $APP_NAME $(cat VERSION). Used by uninstall.sh."
        echo "scope $SCOPE"
        (cd "$STAGE" && find . -type f -o -type l) | sed 's|^\.|file |'
        echo "file $MANIFEST"
    } > "$STAGE$MANIFEST"
    chmod -R go+rX "$STAGE"
    if [[ "$SCOPE" == system ]]; then
        tar -C "$STAGE" -c . | as_root tar -C / -x --no-same-owner --no-overwrite-dir
        # The policy refers to the installed helper, which must belong to root.
        as_root chown root:root "$PREFIX/libexec/$APP_ID/aam-helper"
    else
        tar -C "$STAGE" -c . | tar -C / -x --no-overwrite-dir
    fi
    ok "$(grep -c '^file ' "$STAGE$MANIFEST") files installed"
fi

# --- Desktop integration -------------------------------------------------------------------
if [[ "$DESKTOP" == GNOME ]] && command -v gnome-extensions >/dev/null; then
    if ! gnome-extensions list --enabled 2>/dev/null | grep -qiE 'appindicator|status-?icons|dash-to-panel'; then
        warn "GNOME hides notification-area icons without the AppIndicator extension."
        warn "Install 'AppIndicator and KStatusNotifierItem Support', then log out and in."
        warn "Until then, $APP_NAME opens as a normal window from the application menu."
    fi
fi
[[ ":$PATH:" == *":$PREFIX/bin:"* ]] || warn "$PREFIX/bin is not in your PATH: add it to use 'aamctl' in a terminal."

if [[ -z "$AUTOSTART" ]]; then
    if ask "Start $APP_NAME with the desktop session?" y; then AUTOSTART=y; else AUTOSTART=n; fi
fi
ENTRY="$CONFIG_HOME/autostart/$APP_ID.desktop"
if [[ "$AUTOSTART" == y ]]; then
    if [[ "$DRY_RUN" == 1 ]]; then
        echo "     would create $ENTRY"
    else
        mkdir -p "$(dirname "$ENTRY")"
        printf '[Desktop Entry]\nType=Application\nName=%s\nComment=Manage AI agents\nExec="%s" --tray\nIcon=%s\nTerminal=false\nX-GNOME-Autostart-enabled=true\n' \
            "$APP_NAME" "$PREFIX/bin/aam" "$APP_ID" > "$ENTRY"
        ok "Starts with the session ($ENTRY)"
    fi
fi

# --- Start ---------------------------------------------------------------------------------
if [[ -z "$START" ]]; then
    if [[ -z "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]]; then
        START=n
    elif ask "Start $APP_NAME now?" y; then START=y; else START=n; fi
fi
if [[ "$START" == y ]]; then
    if [[ "$DRY_RUN" == 1 ]]; then
        echo "     would start $PREFIX/bin/aam"
    else
        setsid "$PREFIX/bin/aam" --page dashboard >/dev/null 2>&1 < /dev/null &
        ok "Started"
    fi
fi
ok "Installation finished. To remove it: ./uninstall.sh$([[ "$SCOPE" == system ]] && echo ' --system')"

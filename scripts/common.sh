# shellcheck shell=bash disable=SC2034,SC1090  # globals are used by the sourcing scripts
# SPDX-License-Identifier: MIT
# Shared by install.sh, uninstall.sh and scripts/deps.sh. Sourced, never executed.

APP_ID="ai-agent-manager"
APP_NAME="AI Agent Manager"
ASSUME_YES="${ASSUME_YES:-0}"
DRY_RUN="${DRY_RUN:-0}"

if [[ -t 1 && -z "${NO_COLOR:-}" ]]; then
    _B=$'\e[1m'; _G=$'\e[32m'; _Y=$'\e[33m'; _R=$'\e[31m'; _0=$'\e[0m'
else
    _B=""; _G=""; _Y=""; _R=""; _0=""
fi

step() { printf '%s==>%s %s\n' "$_B" "$_0" "$*"; }
ok()   { printf '%s ok %s %s\n' "$_G" "$_0" "$*"; }
warn() { printf '%swarn%s %s\n' "$_Y" "$_0" "$*" >&2; }
die()  { printf '%serror%s %s\n' "$_R" "$_0" "$*" >&2; exit 1; }

# ask QUESTION DEFAULT(y|n): true for yes. Without a terminal or with --yes, the default applies.
ask() {
    local answer hint="[y/N]"
    [[ "$2" == y ]] && hint="[Y/n]"
    if [[ "$ASSUME_YES" == 1 || ! -t 0 ]]; then
        answer="$2"
    else
        read -r -p "$1 $hint " answer || answer="$2"
        answer="${answer:-$2}"
    fi
    [[ "$answer" =~ ^[YyOo] ]]
}

# run COMMAND...: honors --dry-run.
run() {
    if [[ "$DRY_RUN" == 1 ]]; then
        printf '     would run: %s\n' "$*"
    else
        "$@"
    fi
}

# as_root COMMAND...: through sudo, unless already root.
as_root() {
    if [[ "$(id -u)" -eq 0 ]]; then
        run "$@"
    elif command -v sudo >/dev/null; then
        run sudo "$@"
    else
        die "Administrator rights are needed for: $*"
    fi
}

# detect_system: sets DISTRO_ID, DISTRO_NAME, DISTRO_VERSION, FAMILY and DESKTOP.
# OS_RELEASE may point to another file (tests).
detect_system() {
    local file="${OS_RELEASE:-/etc/os-release}" like
    [[ -r "$file" ]] || die "Cannot read $file: unknown distribution."
    DISTRO_ID="$(. "$file" && echo "${ID:-unknown}")"
    DISTRO_NAME="$(. "$file" && echo "${PRETTY_NAME:-$DISTRO_ID}")"
    DISTRO_VERSION="$(. "$file" && echo "${VERSION_ID:-0}")"
    like="$(. "$file" && echo "${ID_LIKE:-}")"
    case " $DISTRO_ID $like " in
        *" fedora "*|*" rhel "*|*" centos "*) FAMILY=redhat ;;
        *" debian "*|*" ubuntu "*) FAMILY=debian ;;
        *" gentoo "*) FAMILY=gentoo ;;
        *) FAMILY=unknown ;;
    esac
    case "${XDG_CURRENT_DESKTOP:-}" in
        *GNOME*|*Unity*) DESKTOP=GNOME ;;
        *KDE*) DESKTOP=KDE ;;
        *Cinnamon*) DESKTOP=Cinnamon ;;
        *XFCE*) DESKTOP=XFCE ;;
        *MATE*) DESKTOP=MATE ;;
        *LX*) DESKTOP=LXDE/LXQt ;;
        "") DESKTOP=unknown ;;
        *) DESKTOP="${XDG_CURRENT_DESKTOP}" ;;
    esac
}

# gcc_major COMPILER: major version, or 0.
gcc_major() {
    local version
    version="$("$1" -dumpfullversion -dumpversion 2>/dev/null)" || version=0
    echo "${version%%.*}"
}

# use_system_tools: the libraries come from the distribution, so must the linker and pkg-config.
# Homebrew, Conda or Nix often come first in PATH, and their "ld" ignores the system libraries.
use_system_tools() {
    export PATH="/usr/bin:/bin:$PATH"
    unset LIBRARY_PATH LD_LIBRARY_PATH CPATH C_INCLUDE_PATH CPLUS_INCLUDE_PATH COMPILER_PATH GCC_EXEC_PREFIX PKG_CONFIG_PATH
}

# find_compiler: sets CXX to a compiler that provides std::expected (GCC 12 or later).
find_compiler() {
    local candidate
    for candidate in ${CXX:-} /usr/bin/g++ /usr/bin/g++-{15,14,13,12} g++ g++-{15,14,13,12} /opt/rh/gcc-toolset-{15,14,13,12}/root/usr/bin/g++; do
        if command -v "$candidate" >/dev/null && [[ "$(gcc_major "$candidate")" -ge 12 ]]; then
            CXX="$(command -v "$candidate")"
            export CXX
            return 0
        fi
    done
    return 1
}

#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Install what is needed to build and run AI Agent Manager.
#
#   scripts/deps.sh            minimal dependencies (compiler, Qt 6, SQLite, libsecret, libarchive)
#   scripts/deps.sh --dev      also the test, analysis and documentation tools
#   scripts/deps.sh --check    only report what is missing (exit code 1)
#   scripts/deps.sh --print    print the package list of this distribution
#   scripts/deps.sh --print-use    print the USE flags needed on Gentoo
#
# Nothing is done, and no password is asked, when everything is already present.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
# shellcheck source=scripts/common.sh
source scripts/common.sh

DEV=0 CHECK=0 PRINT=0
for option in "$@"; do
    case "$option" in
        --dev) DEV=1 ;;
        --check) CHECK=1 ;;
        --print) PRINT=1 ;;
        --print-use) PRINT=2 ;;
        --yes|-y) ASSUME_YES=1 ;;
        --dry-run) DRY_RUN=1 ;;
        --help|-h) sed -n '3,11s/^# \{0,1\}//p' "$0"; exit 0 ;;
        *) die "Unknown option: $option" ;;
    esac
done

detect_system
use_system_tools

# List of missing components, independent from the package manager.
missing() {
    local module
    find_compiler || echo "C++ compiler (GCC 12 or later)"
    command -v cmake >/dev/null || echo cmake
    command -v pkg-config >/dev/null || { echo pkg-config; return; }
    for module in libsecret-1 sqlite3 libarchive; do
        pkg-config --exists "$module" || echo "$module"
    done
    # Qt does not ship pkg-config files everywhere.
    local qt=""
    qt="$(find /usr/lib /usr/lib64 /usr/local/lib -maxdepth 4 -name Qt6Config.cmake -print -quit 2>/dev/null || true)"
    [[ -n "$qt" ]] || { echo "Qt 6 base"; return; }
    [[ -e "$(dirname "$(dirname "$qt")")/Qt6Svg/Qt6SvgConfig.cmake" ]] || echo "Qt 6 SVG"
    if [[ "$DEV" == 1 ]]; then
        find /usr/lib /usr/lib64 /usr/local/lib -maxdepth 4 -name 'GTestConfig.cmake' -print -quit 2>/dev/null | grep -q . || echo GoogleTest
        for module in shellcheck pandoc; do command -v "$module" >/dev/null || echo "$module"; done
    fi
}

# exists_apt NAME...: first package known to apt.
first_apt() {
    local name
    for name in "$@"; do
        if apt-cache show "$name" >/dev/null 2>&1; then echo "$name"; return; fi
    done
    echo "$1"
}

packages() {
    case "$FAMILY" in
        debian)
            echo g++ cmake make ninja-build pkg-config git ca-certificates
            # Ubuntu 22.04 and its derivatives ship GCC 11 by default.
            [[ "$(apt-cache policy g++ 2>/dev/null | sed -n 's/.*Candidate: *\([0-9]*:\)\{0,1\}\([0-9]*\)\..*/\2/p')" -ge 12 ]] 2>/dev/null || echo g++-12
            echo qt6-base-dev "$(first_apt qt6-svg-dev libqt6svg6-dev)" libgl-dev
            echo libsecret-1-dev libsqlite3-dev libarchive-dev
            [[ "$DEV" == 0 ]] || echo libgtest-dev shellcheck gcovr clang-format pandoc graphviz weasyprint desktop-file-utils
            ;;
        redhat)
            echo gcc-c++ cmake make ninja-build pkgconf-pkg-config git ca-certificates
            [[ "$DISTRO_ID" == fedora || "${DISTRO_VERSION%%.*}" -ge 10 ]] || echo gcc-toolset-13-gcc-c++
            echo qt6-qtbase-devel qt6-qtsvg-devel libsecret-devel sqlite-devel libarchive-devel
            [[ "$DEV" == 0 ]] || echo gtest-devel ShellCheck gcovr clang-tools-extra pandoc graphviz weasyprint desktop-file-utils libasan libubsan
            ;;
        gentoo)
            echo dev-build/cmake dev-build/ninja virtual/pkgconfig dev-vcs/git
            echo dev-qt/qtbase dev-qt/qtsvg app-crypt/libsecret dev-db/sqlite app-arch/libarchive
            [[ "$DEV" == 0 ]] || echo dev-cpp/gtest dev-util/shellcheck dev-util/gcovr app-text/pandoc-cli media-gfx/graphviz dev-python/weasyprint
            ;;
        *) die "Unsupported distribution: $DISTRO_NAME. Install GCC 12+, CMake 3.22+, Qt 6.2+ (Widgets, Network, SVG), SQLite 3, libsecret and libarchive." ;;
    esac
}

# USE flags that the packages above need, one package.use line each.
gentoo_use() {
    echo "dev-qt/qtbase gui widgets network X"
    echo "app-crypt/gcr gtk"
}

if [[ "$PRINT" == 2 ]]; then
    gentoo_use
    exit 0
fi
if [[ "$PRINT" == 1 ]]; then
    packages | tr ' ' '\n'
    exit 0
fi

MISSING="$(missing)"
if [[ -z "$MISSING" ]]; then
    ok "Dependencies present ($DISTRO_NAME)"
    exit 0
fi
printf '%s\n' "$MISSING" | sed 's/^/     missing: /'
[[ "$CHECK" == 0 ]] || exit 1

step "Installing the dependencies on $DISTRO_NAME"
case "$FAMILY" in
    debian)
        as_root apt-get update -qq || warn "apt-get update reported a problem"
        mapfile -t LIST < <(packages | tr ' ' '\n')
        as_root env DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends "${LIST[@]}"
        ;;
    redhat)
        if [[ "$DISTRO_ID" != fedora ]]; then
            # Qt 6 comes from EPEL on RHEL 9; the -devel packages from CodeReady Builder.
            as_root dnf install -y dnf-plugins-core
            rpm -q epel-release >/dev/null 2>&1 || as_root dnf install -y epel-release ||
                as_root dnf install -y "https://dl.fedoraproject.org/pub/epel/epel-release-latest-${DISTRO_VERSION%%.*}.noarch.rpm"
            as_root dnf config-manager --set-enabled crb ||
                as_root subscription-manager repos --enable "codeready-builder-for-rhel-${DISTRO_VERSION%%.*}-$(uname -m)-rpms" ||
                warn "Could not enable the CodeReady Builder repository"
        fi
        mapfile -t LIST < <(packages | tr ' ' '\n')
        as_root dnf install -y "${LIST[@]}"
        ;;
    gentoo)
        mapfile -t LIST < <(packages | tr ' ' '\n')
        warn "Gentoo: put these USE flags in /etc/portage/package.use/ai-agent-manager if emerge asks for them:"
        gentoo_use | sed 's/^/     /' >&2
        as_root emerge --ask=n --noreplace --autounmask-write=n "${LIST[@]}"
        ;;
esac
[[ "$DRY_RUN" == 1 ]] || { REST="$(missing)"; [[ -z "$REST" ]] || die "Still missing: $(tr '\n' ',' <<<"$REST")"; }
ok "Dependencies installed"

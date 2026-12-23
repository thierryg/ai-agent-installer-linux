#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Install, test and uninstall in a clean container of each supported distribution (needs Docker).
#
# Usage: tests/scripts/test_distros.sh [image...]       MAX=3 JOBS=5 LOGS=directory
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/../.." || exit 1
IMAGES=("$@")
[[ ${#IMAGES[@]} -gt 0 ]] || IMAGES=(debian:12 debian:13 ubuntu:22.04 ubuntu:24.04 linuxmintd/mint22-amd64 fedora:latest rockylinux/rockylinux:9 gentoo/stage3:amd64-desktop-openrc)
LOGS="${LOGS:-$(mktemp -d)}"
MAX="${MAX:-3}"
export JOBS="${JOBS:-5}"
mkdir -p "$LOGS"

# Runs as root in the container; the sources are mounted read-only.
read -r -d '' SCRIPT <<'EOF'
set -e
cp -r /src /work && cd /work && rm -rf build*
nproc() { echo "$JOBS"; }; export -f nproc
if grep -qi 'gentoo' /etc/os-release; then
    # Building Qt takes hours: only the resolution of the packages is verified.
    emerge-webrsync -q >/dev/null 2>&1
    scripts/deps.sh --print-use > /etc/portage/package.use/ai-agent-manager
    emerge --pretend --quiet $(scripts/deps.sh --print)
    echo RESULT resolved; exit 0
fi
command -v tar gzip >/dev/null || dnf install -y tar gzip
./install.sh --system --yes --autostart --no-start
scripts/deps.sh --check
aamctl --version && aamctl list --all | grep "Claude Code"
QT_QPA_PLATFORM=offscreen timeout 5 aam --page dashboard || test $? -eq 124
./uninstall.sh --system --yes --purge
test ! -e /usr/local/bin/aam && test ! -e /usr/share/polkit-1/actions/io.github.thierryg.aiagentmanager.policy
echo RESULT installed, started and removed
EOF

test_image() {
    local log="$LOGS/${1//[:\/]/_}.log"
    if docker run --rm -e JOBS -v "$PWD:/src:ro" "$1" bash -c "$SCRIPT" >"$log" 2>&1; then
        echo "PASS $1: $(sed -n 's/^RESULT //p' "$log")"
    else
        echo "FAIL $1 (see $log)"
        return 1
    fi
}

rm -f "$LOGS/failed"
for image in "${IMAGES[@]}"; do
    while [[ "$(jobs -rp | wc -l)" -ge "$MAX" ]]; do wait -n; done
    test_image "$image" || touch "$LOGS/failed" &
done
wait
[[ ! -e "$LOGS/failed" ]]

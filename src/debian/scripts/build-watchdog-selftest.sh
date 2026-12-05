#!/bin/sh
# SPDX-License-Identifier: MIT
# Build the kernel's unmodified watchdog selftest. Never run it on the host.
set -eu
kernel=${1:?kernel source tree}
out=${2:?new absolute output directory}
case "$out" in /*) ;; *) exit 2;; esac
[ ! -e "$out" ]
source=$kernel/tools/testing/selftests/watchdog/watchdog-test.c
header=$kernel/include/uapi/linux/watchdog.h
[ -f "$source" ] && [ -f "$header" ]
for tool in aarch64-linux-gnu-gcc aarch64-linux-gnu-readelf sha256sum; do command -v "$tool" >/dev/null; done
mkdir "$out"
install -D -m644 "$header" "$out/include/linux/watchdog.h"
aarch64-linux-gnu-gcc -static -O2 -Wl,--build-id=none -I "$out/include" \
    "$source" -o "$out/watchdog-test"
aarch64-linux-gnu-readelf -h "$out/watchdog-test" | grep -q AArch64
if aarch64-linux-gnu-readelf -l "$out/watchdog-test" | grep -q INTERP; then exit 1; fi
sha256sum "$source" "$header" "$out/watchdog-test" >"$out/SHA256SUMS"
echo 'RAM_WATCHDOG_SELFTEST_BUILD_PASS; NOT_EXECUTED'

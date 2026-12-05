#!/bin/sh
# SPDX-License-Identifier: MIT
# Small native add-on package; does not replace Debian's live crash processor.
set -eu
out=${1:?new absolute output directory required}
tree=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
case "$out" in /*) ;; *) exit 2;; esac
[ ! -e "$out" ] && [ "$(uname -m)" = aarch64 ]
for command in git cmake ninja c++ pkg-config dpkg-deb sha256sum strip timeout; do command -v "$command" >/dev/null; done
pkg-config --exists Qt6Core Qt6Network libsystemd
commit=525512656667816e277aa2cf137a8512f8a86b4a
mkdir -m700 "$out"
date -Is
git -c advice.detachedHead=false clone -q --depth 1 --branch v6.3.4 https://github.com/KDE/drkonqi.git "$out/upstream"
[ "$(git -C "$out/upstream" rev-parse HEAD)" = "$commit" ]
git -C "$out/upstream" apply --check "$tree/patches/drkonqi-pickup-log-end.patch"
git -C "$out/upstream" apply "$tree/patches/drkonqi-pickup-log-end.patch"
cmake -S "$tree/packages/drkonqi-pickup" -B "$out/build" -G Ninja \
  -DUPSTREAM_SOURCE="$out/upstream" -DCMAKE_BUILD_TYPE=Release \
  "-DCMAKE_CXX_FLAGS=-ffile-prefix-map=$out=/usr/src/m1892-drkonqi"
cmake --build "$out/build" --parallel 4
# A nonexistent UID guarantees the test cannot open a user's crash dialog.
test_uid=2147483646
if getent passwd "$test_uid" >/dev/null; then echo 'test UID is in use' >&2; exit 1; fi
timeout 3 "$out/build/drkonqi-coredump-processor" --pickup --uid "$test_uid"
echo EMPTY_PICKUP_EXITS_SUCCESS=PASS
rc=0
timeout 2 "$out/build/drkonqi-coredump-processor" --uid "$test_uid" || rc=$?
[ "$rc" = 124 ]
echo LIVE_WATCH_STILL_WAITS=PASS
pkg=$out/package
install -D -m755 "$out/build/drkonqi-coredump-processor" "$pkg/usr/libexec/m1892/drkonqi-coredump-processor"
strip --strip-unneeded "$pkg/usr/libexec/m1892/drkonqi-coredump-processor"
install -D -m644 "$tree/packages/drkonqi-pickup/control" "$pkg/DEBIAN/control"
install -D -m644 "$tree/packages/drkonqi-pickup/50-m1892-pickup.conf" \
  "$pkg/usr/lib/systemd/user/drkonqi-coredump-pickup.service.d/50-m1892-pickup.conf"
install -D -m644 "$out/upstream/LICENSES/GPL-3.0-only.txt" "$pkg/usr/share/doc/m1892-drkonqi-pickup/copyright"
dpkg-deb --root-owner-group --build "$pkg" "$out/m1892-drkonqi-pickup.deb"
sha256sum "$out/m1892-drkonqi-pickup.deb" "$pkg/usr/libexec/m1892/drkonqi-coredump-processor"
date -Is

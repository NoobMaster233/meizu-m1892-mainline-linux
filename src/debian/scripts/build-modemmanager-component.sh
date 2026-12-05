#!/bin/sh
# SPDX-License-Identifier: MIT
# Incremental native component validation. Input is a clean, patched upstream
# source tree; this does not replace the full release-runtime builder.
set -eu
src=${1:?source tree}
out=${2:?new absolute output directory}
case "$src:$out" in /*:/*) ;; *) exit 2 ;; esac
[ "$(uname -m)" = aarch64 ]
[ -f "$src/meson.build" ] && [ ! -e "$out" ]
for tool in meson ninja cc pkg-config readelf sha256sum patchelf install; do command -v "$tool" >/dev/null; done
[ "$(df -Pk "$(dirname "$out")" | awk 'NR==2 {print $4}')" -ge 4194304 ]
export PKG_CONFIG_PATH=/opt/m1892-mm-libqmi/lib/aarch64-linux-gnu/pkgconfig
for module in qmi-glib qrtr-glib gio-2.0 gudev-1.0 polkit-gobject-1 libsystemd; do
    pkg-config --exists "$module"
done
export SOURCE_DATE_EPOCH=1789056000
export CFLAGS="-O2 -pipe -fno-ident -ffile-prefix-map=$src=/usr/src/ModemManager"
mkdir -p "$out"
date -u +%FT%TZ >"$out/STARTED"
meson setup "$out/build" "$src" --buildtype=release --prefix=/opt/m1892-modemmanager \
    --libdir=lib/aarch64-linux-gnu -Dtests=true -Dexamples=false \
    -Dintrospection=false -Dman=false -Dbash_completion=false -Dmbim=false \
    -Dudevdir=/usr/lib/udev -Dqmi=true -Dqrtr=true -Dbuiltin_plugins=true \
    -Dplugin_generic=enabled -Dplugin_qcom_soc=enabled -Dsystemd_journal=true \
    -Dsystemd_suspend_resume=true -Dsystemdsystemunitdir=no -Dpolkit=strict \
    -Dauto_features=disabled \
    '-Ddist_version="1.25.95_git20260709-m1892ims1-secondary-rx1"' \
    -Dc_link_args='-Wl,--build-id=none,-rpath,/opt/m1892-modemmanager/lib/aarch64-linux-gnu:/opt/m1892-mm-libqmi/lib/aarch64-linux-gnu' \
    >"$out/setup.log" 2>&1 || { tail -60 "$out/setup.log"; exit 1; }
meson compile -C "$out/build" -j 4 ModemManager test-sms-list test-sms-part-3gpp \
    >"$out/build.log" 2>&1 || { tail -80 "$out/build.log"; exit 1; }
meson test -C "$out/build" --no-rebuild --print-errorlogs test-sms-list test-sms-part-3gpp \
    >"$out/test.log" 2>&1 || { cat "$out/test.log"; exit 1; }
readelf -h "$out/build/src/ModemManager" | grep -q AArch64
install -m755 "$out/build/src/ModemManager" "$out/ModemManager"
patchelf --set-rpath /opt/m1892-modemmanager/lib/aarch64-linux-gnu:/opt/m1892-mm-libqmi/lib/aarch64-linux-gnu "$out/ModemManager"
sha256sum "$out/ModemManager" >"$out/SHA256SUMS"
dpkg-query -W -f='${binary:Package}\t${Version}\n' gcc libc6-dev meson ninja-build \
    libglib2.0-dev libqrtr-glib-dev patchelf >"$out/build-packages.tsv"
date -u +%FT%TZ >"$out/FINISHED"
cat "$out/test.log" "$out/SHA256SUMS"

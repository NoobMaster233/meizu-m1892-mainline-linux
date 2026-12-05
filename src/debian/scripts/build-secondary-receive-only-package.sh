#!/bin/sh
# SPDX-License-Identifier: MIT
# Native, small component build only. No modem or service operations.
set -eu
out=${1:?new absolute output directory required}
tree=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
case "$out" in /*) ;; *) exit 2;; esac
[ ! -e "$out" ] && [ "$(uname -m)" = aarch64 ]
for command in cc pkg-config cmp dpkg-deb install readelf sha256sum stat df; do command -v "$command" >/dev/null; done
case "$(stat -f -c %T "$(dirname "$out")")" in ext2/ext3|ext4) ;; *) exit 2;; esac
[ "$(df -Pk "$(dirname "$out")" | awk 'NR==2 {print $4}')" -gt 131072 ]
pkg-config --atleast-version=1.32 qmi-glib
pkg-config --exists qrtr-glib gio-2.0
source=$tree/scripts/inspect-qmi-subscriptions.c
files=$tree/packages/secondary-receive-only
[ -s "$source" ] && [ -s "$files/control" ]
umask 077
mkdir "$out"
for variant in a b; do
    cc -O2 -Wall -Wextra -Werror -fno-ident -Wl,--build-id=none \
        "-ffile-prefix-map=$tree=/usr/src/m1892-cellular-policy" \
        "$source" -o "$out/utility-$variant" \
        $(pkg-config --cflags --libs qmi-glib qrtr-glib gio-2.0)
done
cmp "$out/utility-a" "$out/utility-b"
readelf -h "$out/utility-a" | grep -q AArch64
pkg=$out/package
install -D -m755 "$out/utility-a" "$pkg/usr/libexec/m1892/qmi-subscriptions"
install -D -m644 "$files/control" "$pkg/DEBIAN/control"
for hook in postinst prerm postrm; do install -m755 "$files/$hook" "$pkg/DEBIAN/$hook"; done
install -D -m644 "$files/m1892-secondary-receive-only.service" \
    "$pkg/usr/lib/systemd/system/m1892-secondary-receive-only.service"
install -D -m644 "$files/20-modemmanager-lifecycle.conf" \
    "$pkg/usr/lib/systemd/system/m1892-cellular-prepare.service.d/20-modemmanager-lifecycle.conf"
for doc in copyright README; do
    install -D -m644 "$files/$doc" "$pkg/usr/share/doc/m1892-secondary-receive-only/$doc"
done
find "$pkg" -exec touch -h -d @1789056000 {} +
SOURCE_DATE_EPOCH=1789056000 dpkg-deb --root-owner-group --build "$pkg" "$out/m1892-secondary-receive-only.deb"
(cd "$out" && sha256sum m1892-secondary-receive-only.deb package/usr/libexec/m1892/qmi-subscriptions >SHA256SUMS)
printf 'component=m1892-secondary-receive-only\nsource_sha256=%s\nreproducible_local_ab=yes\nenabled_by_default=no\n' \
    "$(sha256sum "$source" | cut -d ' ' -f1)" >"$out/BUILD-METADATA.txt"
echo SECONDARY_RECEIVE_ONLY_PACKAGE_BUILD_PASS

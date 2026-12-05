#!/bin/sh
# SPDX-License-Identifier: MIT
# Clean component replay from fixed upstream archive + tracked patches.
set -eu
archive=${1:?fixed upstream source archive}
out=${2:?new absolute directory}
tree=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
case "$out" in /*) ;; *) exit 2;; esac
[ ! -e "$out" ] && [ "$(uname -m)" = aarch64 ]
for tool in tar patch sha256sum df; do command -v "$tool" >/dev/null; done
[ "$(df -Pk "$(dirname "$out")" | awk 'NR==2 {print $4}')" -ge 4194304 ]
expected=aa9bcdceae348c49c53db9935942dbacf3a9d4d146499b8ca6d98526d9c5f56e
ims_patch=$tree/patches/modemmanager-qmi-sms-ims-domain.patch
patches="$ims_patch
$tree/patches/modemmanager-qmi-primary-gw-identity.patch
$tree/patches/modemmanager-qmi-secondary-receive-only.patch
$tree/patches/modemmanager-m1892-iwlan-sms-inbox.patch"
printf '%s\n' "$patches" | while IFS= read -r p; do [ -s "$p" ]; done
[ "$(sha256sum "$archive" | cut -d ' ' -f1)" = "$expected" ]
mkdir -p "$out/source"
tar -xzf "$archive" --strip-components=1 -C "$out/source"
printf '%s\n' "$patches" | while IFS= read -r p; do
    patch --fuzz=0 -p1 -d "$out/source" <"$p"
    sha256sum "$p" >>"$out/PATCHES.sha256"
done
sh "$tree/scripts/build-modemmanager-component.sh" "$out/source" "$out/output"
printf 'upstream_commit=d776ea38d29ca472a12323c1d45002ee19a66f57\nsource_archive_sha256=%s\nresult=pass\n' \
    "$expected" >"$out/BUILD-METADATA.txt"

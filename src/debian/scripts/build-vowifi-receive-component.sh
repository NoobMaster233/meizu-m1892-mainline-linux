#!/bin/sh
# SPDX-License-Identifier: MIT
# Clean, offline-device component reconstruction. Never contacts a SIM/carrier.
set -eu
archive=${1:?pinned ims-go source archive required}
out=${2:?new absolute output directory required}
go=${M1892_GO:-go}
tree=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
case "$out" in /*) ;; *) exit 2;; esac
[ -f "$archive" ] && [ ! -e "$out" ]
for tool in tar patch jq sha256sum readelf cp; do command -v "$tool" >/dev/null; done
command -v "$go" >/dev/null
[ "$(df -Pk "$(dirname "$out")" | awk 'NR==2 {print $4}')" -ge 4194304 ]
case "$(stat -f -c %T "$(dirname "$out")")" in ext2/ext3|ext4) ;; *) exit 2;; esac
wwan_patches='wwan-go-slot-scoped-sim wwan-go-preserve-partial-isim'
ims_patches='ims-go-require-active-slot ims-go-protected-wlan-pani ims-go-receive-ipv4-only ims-go-bounded-receive-observation ims-go-netstack-tcp-accept-lock-order ims-go-observation-register-lease ims-go-own-contact-deregister-retry ims-go-deregister-retry-tcp-keepalive ims-go-owner-wifi-sms-service ims-go-m1892-unified-sms-queue'
for name in $wwan_patches $ims_patches; do
    [ -s "$tree/patches/$name.patch" ]
done
# The published archive is the SMS build's corresponding source at the
# pinned revision, without the unrelated codec trees and standards copies.
[ "$(sha256sum "$archive" | cut -d ' ' -f1)" = bba09d3f05935f997cbd999642149cd524e436a6f918d55a961932fc0b819062 ]
export GOTOOLCHAIN=local
export GOMAXPROCS=${GOMAXPROCS:-4}
mkdir -p "$out/upstream" "$out/artifacts"
date -u +%FT%TZ >"$out/artifacts/STARTED"
tar -xzf "$archive" --strip-components=1 -C "$out/upstream"
cd "$out/upstream"
"$go" mod download -json github.com/damonto/wwan-go@v0.0.1 >"$out/artifacts/dependency.json"
[ "$(jq -r .Sum "$out/artifacts/dependency.json")" = 'h1:pqds/qJL+CRHAazo9HwpJsOM4byZbKmoscOVZ/Axnow=' ]
dependency=$(jq -er .Dir "$out/artifacts/dependency.json")
[ -d "$dependency" ]
cp -a "$dependency" "$out/wwan-go-patched"
chmod -R u+w "$out/wwan-go-patched"
for name in $wwan_patches; do
    patch --fuzz=0 -p1 -d "$out/wwan-go-patched" <"$tree/patches/$name.patch"
done
for name in $ims_patches; do
    patch --fuzz=0 -p1 -d "$out/upstream" <"$tree/patches/$name.patch"
done
"$go" mod edit -replace=github.com/damonto/wwan-go=../wwan-go-patched
"$go" mod verify >"$out/artifacts/module-verification.log"
(cd "$out/wwan-go-patched" && "$go" test -p 4 ./... && "$go" test -race -p 4 ./sim ./sim/command ./qcom) >"$out/artifacts/wwan-tests.log" 2>&1
"$go" test -p 4 ./... >"$out/artifacts/ims-tests.log" 2>&1
"$go" vet -p 4 ./... >"$out/artifacts/vet.log" 2>&1
CGO_ENABLED=0 GOOS=linux GOARCH=arm64 "$go" build -p 4 -trimpath -buildvcs=false \
    -o "$out/artifacts/ims-vowifi" ./examples
readelf -h "$out/artifacts/ims-vowifi" | grep -q AArch64
"$go" version -m "$out/artifacts/ims-vowifi" >"$out/artifacts/go-build-info.txt"
sha256sum "$out/artifacts/ims-vowifi" >"$out/artifacts/SHA256SUMS"
for name in $wwan_patches $ims_patches; do
    sha256sum "$tree/patches/$name.patch" >>"$out/artifacts/PATCHES.sha256"
done
printf 'ims_go_commit=aa8ca85cf678a10cb2272457dce3d68b5b646ea2\nwwan_go_version=v0.0.1\nlive_device_test=not-performed-by-builder\n' >"$out/artifacts/BUILD-METADATA.txt"
date -u +%FT%TZ >"$out/artifacts/FINISHED"
cat "$out/artifacts/SHA256SUMS"
echo VOWIFI_COMPONENT_BUILD_PASS

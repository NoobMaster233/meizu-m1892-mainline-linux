#!/bin/sh
# SPDX-License-Identifier: MIT
# Native Debian payload closure using the distribution's initramfs-tools hook.
# No device reads/writes beyond ordinary package files; no filesystem repair.
set -eu
out=${1:?new absolute output directory}
tree=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
case "$out" in /*) ;; *) exit 2;; esac
[ ! -e "$out" ] && [ "$(uname -m)" = aarch64 ]
for tool in dpkg dpkg-query readelf sha256sum tar chroot mknod; do command -v "$tool" >/dev/null; done
[ -f /usr/share/initramfs-tools/hook-functions ]
[ -s "$tree/initramfs/e2fsck.conf" ]
mkdir -p "$out/root"
packages='e2fsprogs initramfs-tools-core libext2fs2t64 libcom-err2 libblkid1 libuuid1 libc6'
dpkg --verify $packages >"$out/package-verify.txt"
# Allow modified conffiles, but reject altered package binaries/libraries.
if grep -vE '^.{9} c ' "$out/package-verify.txt" | grep -q .; then
    echo 'Changed distribution payload: review package-verify.txt' >&2
    exit 1
fi
dpkg-query -W -f='${binary:Package}\t${Version}\t${Architecture}\n' $packages >"$out/packages.tsv"
export DESTDIR="$out/root"
verbose=n
DPKG_ARCH=arm64
export verbose DPKG_ARCH
# Debian hook-functions is not nounset-clean; confine that to payload copying.
set +u
. /usr/share/initramfs-tools/hook-functions
copy_exec /usr/sbin/e2fsck /usr/sbin/e2fsck
set -u
# The existing device initramfs has a real /lib for kernel modules, whereas
# mkinitramfs normally creates a top-level merged-/usr alias before hooks.
# Supply only the loader/library aliases; never replace that /lib directory.
mkdir -p "$out/root/lib"
ln -s ../usr/lib/aarch64-linux-gnu "$out/root/lib/aarch64-linux-gnu"
ln -s ../usr/lib/ld-linux-aarch64.so.1 "$out/root/lib/ld-linux-aarch64.so.1"
install -D -m644 "$tree/initramfs/e2fsck.conf" "$out/root/etc/e2fsck.conf"
readelf -h "$out/root/usr/sbin/e2fsck" | grep -q AArch64
mkdir "$out/root/dev"
mknod -m666 "$out/root/dev/null" c 1 3
chroot "$out/root" /usr/sbin/e2fsck -V >"$out/native-version.txt" 2>&1
rm "$out/root/dev/null"
rmdir "$out/root/dev"
(cd "$out/root" && find . -type f -print0 | sort -z | xargs -0 sha256sum) >"$out/FILES.sha256"
tar --sort=name --mtime=@1788739200 --owner=0 --group=0 --numeric-owner \
    -C "$out/root" -cf "$out/fsck-runtime.tar" .
gzip -n "$out/fsck-runtime.tar"
(cd "$out" && sha256sum fsck-runtime.tar.gz FILES.sha256 packages.tsv >SHA256SUMS)
echo INITRAMFS_FSCK_RUNTIME_BUILD_PASS

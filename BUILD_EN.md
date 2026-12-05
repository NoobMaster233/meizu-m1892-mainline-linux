# Source and builds

[简体中文](BUILD.md) | English

For a first flash, use the [prebuilt installer](PACKAGE_INSTALL_EN.md). This
page is for rebuilding the December maintenance components or developing the port.

```sh
git clone --branch debian13-2026.12-preview.3 https://github.com/NoobMaster233/meizu-m1892-mainline-linux.git
cd meizu-m1892-mainline-linux
python3 tools/verify-source.py .
sh tools/check-source.sh
```

The source checks use Linux/WSL, Git, Python 3, Bash, util-linux and
systemd-sysusers. The local account tests use unprivileged user namespaces.
The branch also runs these checks in the `Debian source contract` GitHub Actions
workflow.

## Rebuild the maintenance components

Download the source archive and checksums from the [maintenance release](https://github.com/NoobMaster233/meizu-m1892-mainline-linux/releases/tag/debian13-2026.12-preview.3).
The `upstream/` archives pair with `src/debian/patches/` at this tag.

- **Desktop collector:** Run the [DrKonqi builder](src/debian/scripts/build-drkonqi-pickup.sh)
  on Debian 13 ARM64 to build the standalone `.deb`.
- **Communications:** [ModemManager](src/debian/scripts/rebuild-modemmanager-component.sh)
  and [Spacebar](src/debian/scripts/build-stage5-spacebar.sh) use Debian ARM64
  build libraries, pinned upstream sources and the patches from this branch.
  Spacebar uses a verified Debian ARM64 root filesystem tar as its SDK input.
  ModemManager uses the port's QMI/QRTR development libraries.
  The [IMS builder](src/debian/scripts/build-vowifi-receive-component.sh) runs
  the tests, race checks and vet before building its ARM64 binary with Go 1.27.4.
  [Select your own SIM slot and carrier](WIFI_SMS_EN.md) when enabling it.
- **Power:** Apply the [charge threshold patch](src/debian/maintenance/power/pmi8998-m1892-native-charge-thresholds.patch)
  followed by the [charging status patch](src/debian/maintenance/power/pmi8998-m1892-charge-status-readback.patch)
  when building your M1892 kernel.
- **Recovery:** The [initramfs filesystem checker build](src/debian/scripts/build-initramfs-fsck-runtime.sh)
  and the [Boot derivation tool](src/debian/scripts/derive-filesystem-check-boot.py)
  work with the matching recovery, boot and module inputs.

For example, from the source checkout, set `INPUTS` to the extracted
`upstream/` and `OUT` to an existing parent directory on a native Linux
filesystem. Use absolute paths:

```sh
sh src/debian/scripts/rebuild-modemmanager-component.sh "$INPUTS/modemmanager-d776ea3.tar.gz" "$OUT/modemmanager"
sh src/debian/scripts/build-stage5-spacebar.sh /path/to/debian-arm64-base.tar "$INPUTS/spacebar-ba754af.tar.gz" "$OUT/spacebar"
sh src/debian/scripts/build-vowifi-receive-component.sh "$INPUTS/ims-go-aa8ca85-sms-source.tar.gz" "$OUT/ims"
sh src/debian/scripts/build-drkonqi-pickup.sh "$OUT/drkonqi"
```

Give each component a new output directory. Put the matching `.sha256` beside
the Debian base tar for Spacebar. Build ModemManager and DrKonqi on ARM64 Debian.

The shared kernel, device tree and builders are under `src/public-release/`.
For a first Debian installation, use the matching complete ZIP. Its installer
reads the required stock firmware locally from the phone.

# Installing the December maintenance update

[简体中文](MAINTENANCE.md) | English

Choose what you need from the [release page](https://github.com/NoobMaster233/meizu-m1892-mainline-linux/releases/tag/debian13-2026.12-preview.3):

| What you want to do | Download |
| --- | --- |
| Update the desktop crash-report collector | `m1892-drkonqi-pickup_6.3.4-1m1892.1_arm64.deb` |
| Configure Wi-Fi SMS for your own SIM and carrier | `m1892-debian13-wifi-sms-2026.12-preview.3-arm64.tar.gz` · [setup guide](WIFI_SMS_EN.md) |
| Rebuild components or work on the kernel, charging and recovery | `m1892-debian13-component-sources-2026.12.tar.gz` · [build guide](BUILD_EN.md) |

For an optional receiver configured for your own SIM, see the [Wi-Fi SMS source and setup](WIFI_SMS_EN.md).

For a first installation, follow the [full installation guide](PACKAGE_INSTALL_EN.md).
The downloads above are maintenance components for an M1892 already running
Debian 13 + Plasma Mobile.

## Desktop package

Download the `.deb` and `SHA256SUMS` from the same release. On the phone,
open a terminal in the download directory:

```sh
sha256sum -c --ignore-missing SHA256SUMS
```

Once the named `.deb` reports `OK`, install it:

```sh
sudo apt install ./m1892-drkonqi-pickup_6.3.4-1m1892.1_arm64.deb &&
  systemctl --user daemon-reload
```

The new startup collector is
used the next time you sign in. To restore the original, run
`sudo apt remove m1892-drkonqi-pickup`, then run `systemctl --user daemon-reload`
as your desktop user and sign in again. Your account, files, messages and Boot
stay in place.

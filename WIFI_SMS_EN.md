# Wi-Fi SMS: configure your own SIM

[简体中文](WIFI_SMS.md) | English

Spacebar continues to handle ordinary cellular messages. The optional Wi-Fi
receiver uses the same inbox, notifications and multipart text handling.
It starts only when enabled by the owner. It leaves eSIM selection, the
default data SIM and roaming settings alone.

## Select your SIM and carrier

The service receives on one already active SIM at a time. Choose physical
slot **1 or 2**. The modem's logical subscription mapping is read back before
registration. Use a SIM provisioned for Wi-Fi SMS and its matching IMS configuration.

Create root-owned `/etc/m1892/wifi-sms/` with mode `0700`. Use the example files
below and set both resulting configuration files to mode `0600`:

| File | Settings |
| --- | --- |
| `service.json` ([example](src/debian/userspace/vowifi/service.example.json)) | Set `slot` to 1 or 2. Set `ipv4Only` to `true` when required by the carrier. Provide a local ICCID if you want to pin the configuration to a particular SIM. |
| `ims.json` ([example](src/debian/userspace/vowifi/ims.example.json)) | Enter the selected SIM's MCC, MNC and carrier ePDG hostname and the corresponding IMS settings. |

Check the files with `sudo /usr/libexec/m1892/ims-wifi-sms -check-wifi-sms-config -carrier-config-dir /etc/m1892/wifi-sms`.
The check does not open a modem or register. During reception, DNS follows
the system configuration and IMS uses Wi-Fi. Manage cellular data and roaming
in the ordinary system settings.

## Deploy the components

Download `m1892-debian13-wifi-sms-2026.12-preview.3-arm64.tar.gz` and `SHA256SUMS` from the [release](https://github.com/NoobMaster233/meizu-m1892-mainline-linux/releases/tag/debian13-2026.12-preview.3).
Run `sha256sum -c --ignore-missing SHA256SUMS` and extract the archive after
this file reports OK. Programs are in `bin/` and examples in `config/`.
You can also [build the three components](BUILD_EN.md#rebuild-the-maintenance-components).
Back up files with the same names, and work from the phone's
terminal when no call is in progress. Use only one Wi-Fi receiver service at a time.

| Build output | Installed path |
| --- | --- |
| ModemManager | `/usr/libexec/m1892/ModemManager-wifi-sms` |
| Spacebar daemon | `/usr/libexec/m1892/spacebar-daemon-wifi-sms` |
| IMS executable (`ims-wifi-sms` in the archive; build name `ims-vowifi`) | `/usr/libexec/m1892/ims-wifi-sms` |

Install the executables root-owned with mode `0755`. Install the
[systemd files](src/debian/userspace/vowifi/) with mode `0644`:

- Put `m1892-iwlan-sms.conf` in `/etc/tmpfiles.d/` and run
  `sudo systemd-tmpfiles --create m1892-iwlan-sms.conf`.
- Put `30-m1892-iwlan-sms.conf` in `/etc/systemd/system/ModemManager.service.d/`
  and `20-m1892-spacebar-iwlan.conf` in
  `/etc/systemd/user/app-org.kde.spacebar.daemon@autostart.service.d/`.
- Put `m1892-wifi-sms.service` in `/etc/systemd/system/`. Reload system and
  user units, restart ModemManager and the Spacebar daemon, then restore any
  previously running cellular IMS services. Check ordinary messaging and
  networking before running `sudo systemctl start m1892-wifi-sms.service`.

Check registration with `sudo journalctl -b -u m1892-wifi-sms.service` and read
incoming Wi-Fi texts in Spacebar. To start it automatically, explicitly run
`sudo systemctl enable m1892-wifi-sms.service`.

To pause it, run `sudo systemctl disable --now m1892-wifi-sms.service`. To roll
back, remove the service overrides added here, restore the original files,
reload and restart the standard messaging components. Keep your messages and queue.

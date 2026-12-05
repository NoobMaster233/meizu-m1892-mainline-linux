# Communications components and Wi-Fi SMS

[简体中文](WIFI_SMS.md) | English

For M1892 owners running this Debian 13 port with physical SIM slot 2 already
enabled and independently checked. The archive contains ARM64 ModemManager,
Spacebar and IMS components and their systemd configuration. When you opt in,
German O2 Wi-Fi texts and cellular messages share the Spacebar inbox.

## Prepare

1. Download `m1892-debian13-comms-2026.12-arm64.tar.gz` and `SHA256SUMS` from
   the [maintenance release](https://github.com/NoobMaster233/meizu-m1892-mainline-linux/releases/tag/debian13-2026.12-preview.2). Run `sha256sum -c --ignore-missing SHA256SUMS`
   and extract the archive after its checksum reports `OK`. Paths below are
   relative to the extracted directory.
2. Use an active German O2 SIM (network code `262/03`) in physical slot 2 with
   Wi-Fi SMS provisioned.
   This is a receive-only text SMS setup. Keep cellular data and roaming off
   for the secondary SIM. Run `sudo /usr/libexec/m1892/qmi-subscriptions --live-data-settings`
   and continue once both `data_service_enabled` and `data_roaming_enabled` are
   `0` for `dsd_subscription=2`. Installing the utility only provides tools
   and an inactive policy unit; prepare slot 2 separately before this setup.
3. Create root-owned `/etc/m1892/vowifi-receive/` with mode `0700`. Copy
   `config/o2-de-carrier-candidate.json` to `ims.json` there. Add `iccidPrefix`
   to the single profile and enter the **full ICCID** of the secondary SIM as a
   JSON string containing 18–22 digits. Omit any trailing F padding.
   Copy `config/empty-entitlement-catalog.json` to `wfc.json`; its value is
   `[]`. Keep both files root-owned with mode `0600` and keep the ICCID on
   the phone.

To build the subscription tool, use ARM64 Debian 13 with `build-essential`,
`pkg-config`, `libqmi-glib-dev`, `libqrtr-glib-dev` and `libglib2.0-dev`.
From the source checkout, choose a new output directory on ext4:

```sh
sh src/debian/scripts/build-secondary-receive-only-package.sh "$PWD/m1892-secondary-build"
```

Transfer `m1892-secondary-receive-only.deb` to the phone. Install it with
`sudo apt install ./m1892-secondary-receive-only.deb` and perform the slot 2
readback above.

## Install and enable

Work from a terminal on the phone. Back up any existing binaries and
configuration with the same names, and note which of the primary-SIM services
`m1892-81voltd.service` and `m1892-qcom-imsd.service` are active. Install the
three files in `bin/` to `/usr/libexec/m1892/` (root-owned, mode `0755`).
Copy these files from `config/` with mode `0644`:

| File | Destination directory |
| --- | --- |
| `m1892-iwlan-sms.conf` | `/etc/tmpfiles.d/` |
| `30-m1892-iwlan-sms.conf` | `/etc/systemd/system/ModemManager.service.d/` |
| `20-m1892-spacebar-iwlan.conf` | `/etc/systemd/user/app-org.kde.spacebar.daemon@autostart.service.d/` |
| `m1892-vowifi-receive.service` | `/etc/systemd/system/` |
| `20-spacebar-bridge.conf` | `/etc/systemd/system/m1892-vowifi-receive.service.d/` |

Run `sudo systemd-tmpfiles --create m1892-iwlan-sms.conf` to create the private
queue. Choose a time when you are not on a call. Run `sudo systemctl daemon-reload`
and restart `ModemManager.service`. Restore the primary-SIM services you
noted, then run `systemctl --user daemon-reload` and
restart `app-org.kde.spacebar.daemon@autostart.service` in your desktop session.
Then run `sudo systemctl enable --now m1892-vowifi-receive.service`.
Check registration with `sudo journalctl -u m1892-vowifi-receive.service -b`.
The log message `Wi-Fi SMS receiver registered on Wi-Fi only` shows that
registration is ready. Incoming texts appear in your usual Messages app.

## Pause or roll back

Run `sudo systemctl disable --now m1892-vowifi-receive.service` to stop Wi-Fi
reception. To roll back the communications components, let Spacebar handle
queued messages or save the queue for later recovery. Remove the service
drop-ins and unit added here, and restore any original binaries and
configuration files you backed up. Reload the system and user units and restart
ModemManager and the Spacebar user service. Restore the primary-SIM services
that were originally running. Keep the queue and your private configuration
for later recovery; your Spacebar messages remain in place.

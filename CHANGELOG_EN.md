# Changelog

[简体中文](CHANGELOG.md) | English

## 2026.12 · Maintenance update

An update for devices already running Debian 13 + Plasma Mobile. Your account,
files and messages stay in place. [Download and update guide](MAINTENANCE_EN.md)

- **Desktop:** The startup crash-report collector exits when it reaches the end
  of its journal scan. Live crash processing continues as usual. The desktop fix
  is available as a standalone Debian package.
- **Battery:** Kernel patches add native start and stop charge thresholds and
  report live charging status to desktop applications through UPower.
- **Recovery and builds:** Updated boot-time filesystem checks, watchdog
  settings, and component build recipes. See the [build guide](BUILD_EN.md).
- **Messaging source:** The optional [Wi-Fi receiver](WIFI_SMS_EN.md) is
  separate from carrier configuration. Owners choose an already active SIM
  slot. Spacebar uses one inbox; data, roaming and the default SIM stay under
  the existing system settings.

## 2026.10 · First installation preview

A prebuilt Debian 13 + Plasma Mobile bundle for M1892 with a Windows installer,
first-boot account setup and local stock firmware import.
[Full installer and instructions](PACKAGE_INSTALL_EN.md)

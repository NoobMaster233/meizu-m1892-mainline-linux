# Changelog

[简体中文](CHANGELOG.md) | English

## 2026.12 · Maintenance update

An update for devices already running Debian 13 + Plasma Mobile. Your account,
files and messages stay in place. [Download and update guide](MAINTENANCE_EN.md)

- **Desktop:** The startup crash-report collector exits when it reaches the end
  of its journal scan. Live crash processing continues as usual. The desktop fix
  is available as a standalone Debian package.
- **Messaging:** ModemManager handles primary-SIM identification and incoming
  messages on the second SIM. The optional German O2 Wi-Fi SMS component uses the
  same Spacebar inbox as cellular messages, assembles multipart texts, and
  acknowledges handoff after saving. The Wi-Fi profile is receive-only.
- **Battery:** Kernel patches add native start and stop charge thresholds and
  report live charging status to desktop applications through UPower.
- **Recovery and builds:** Updated boot-time filesystem checks, watchdog
  settings, and component build recipes. See the [build guide](BUILD_EN.md).

## 2026.10 · First installation preview

A prebuilt Debian 13 + Plasma Mobile bundle for M1892 with a Windows installer,
first-boot account setup and local stock firmware import.
[Full installer and instructions](PACKAGE_INSTALL_EN.md)

# Features and limitations

[简体中文](KNOWN_ISSUES.md) | English

This is the M1892 feature overview. The [December maintenance components](MAINTENANCE_EN.md)
are optional updates for an existing installation.

| Feature | Evidence and limitations |
|---|---|
| Desktop, display, touch | Plasma Mobile, FD630 hardware rendering, touch, brightness and blank/wake have device evidence. Some desktop applications do not fit narrow screens. |
| Sensors | Accelerometer, rotation, light and proximity have test evidence. Rotation behavior can vary by application. |
| Networking | 2.4/5 GHz Wi-Fi and LTE data tested. Each device reads its own factory WLAN identity; no shared owner MAC is shipped. |
| Calls and SMS | Cellular SMS, calls and receiver/speaker/microphone routes have been tested. The December components add [German O2 secondary-SIM Wi-Fi texts](WIFI_SMS_EN.md) to the same Spacebar inbox. Use a device known to work for emergency calls. |
| Bluetooth | HID pairing/reconnection tested. This does not establish support for every headset or peripheral. |
| Audio and video | Speaker, recording and call routes tested. Venus H.264 decoding is limited to integrated application paths, not every browser or codec. |
| USB and charging | USB host gamepad, limited charge-through and 5 V charging tested. The December sources include [native charge thresholds](src/debian/maintenance/power/pmi8998-m1892-native-charge-thresholds.patch). |
| Docker and gaming | Docker, RetroArch and Gamescope have test evidence. Steam/translation compatibility and performance vary; no games or accounts are included. |
| Storage | Installation/expansion tested on 128 GB hardware. 64 GB has logic tests only. Unexpected power loss has caused ext4 damage; keep backups. |
| Suspend | Manual and automatic suspend are disabled by default. Long suspend/resume remains unreliable. Screen-off keeps the system running; phone-level battery life is not achieved. |
| Camera, fingerprint, NFC | No usable camera release; fingerprint and NFC are unsupported. |
| Overclocking | Public GPU default is 710 MHz. CPU uses hardware-defined states. Device-specific tuning is not a stability guarantee for other units. |

Initial setup and some settings pages may have upstream layout limitations.
Encrypted KWallet may require unlocking once per session with automatic login.
Plaintext login passwords are not saved to bypass this.

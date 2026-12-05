# Licenses

[简体中文](LICENSES.md) | English

This mixed-license source snapshot retains each file's SPDX, copyright and
upstream notices. Original integration scripts use MIT unless stated otherwise;
the public tree includes `src/public-release/licenses/MIT.txt`.
Kernel/device-tree changes use GPL-2.0 or the compatible
license named in each file. EDK2 uses BSD-2-Clause-Patent and component licenses.
KDE, Mesa, PipeWire, ModemManager, libqmi, callaudiod, 81voltd, qcom-imsd, Gamescope
and MangoHud retain their respective upstream licenses. Shared license texts are
under `src/public-release/licenses/`; builders pin upstream sources and revisions.

The maintenance release provides standalone desktop and communications
components. The desktop package includes its license under
`/usr/share/doc/m1892-drkonqi-pickup/copyright`; the communications archive
includes licenses and copyright notices under `licenses/`. The companion
source archive contains the pinned upstream sources. Patches and build recipes
are in this branch.

The full installer imports stock firmware locally from the target phone. Unique
device data, private configurations, games, media and application accounts
remain with their owners.

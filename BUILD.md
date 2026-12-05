# 源码与构建

简体中文 | [English](BUILD_EN.md)

第一次刷机可以直接使用[预编译完整安装包](PACKAGE_INSTALL.md)。本页面向希望重建
12 月维护组件或继续适配的人。

```sh
git clone --branch debian13-2026.12-preview.3 https://github.com/NoobMaster233/meizu-m1892-mainline-linux.git
cd meizu-m1892-mainline-linux
python3 tools/verify-source.py .
sh tools/check-source.sh
```

源码检查使用 Linux/WSL、Git、Python 3、Bash、util-linux 和 systemd-sysusers。
允许非特权用户命名空间的 Linux 主机可以直接跑账户测试；也可在 GitHub Actions
查看本分支的 `Debian source contract` 结果。

## 重建维护组件

从[维护发布页](https://github.com/NoobMaster233/meizu-m1892-mainline-linux/releases/tag/debian13-2026.12-preview.3)取源码归档和校验值。源码归档中的
`upstream/` 与本标签的 `src/debian/patches/` 配套。

- **桌面收集程序**：在 Debian 13 ARM64 上运行
  [DrKonqi 构建器](src/debian/scripts/build-drkonqi-pickup.sh)，生成独立 `.deb`。
- **通信**：[ModemManager](src/debian/scripts/rebuild-modemmanager-component.sh)和
  [Spacebar](src/debian/scripts/build-stage5-spacebar.sh)使用 Debian ARM64 SDK、
  固定上游归档和同分支补丁。Spacebar 构建器接收已校验的 Debian ARM64 根文件系统
  tar 作为 SDK 输入。ModemManager 使用本项目的 QMI/QRTR 开发库。
  [IMS 接入](src/debian/scripts/build-vowifi-receive-component.sh)使用固定 Go 源码，
  以 Go 1.27.4 运行单元测试、竞态测试和 vet 后生成 ARM64 程序。部署时由机主
  [选择自己的卡槽和运营商](WIFI_SMS.md)，普通系统使用现有 SIM 和网络设置。
- **电源**：[充电阈值](src/debian/maintenance/power/pmi8998-m1892-native-charge-thresholds.patch)
  与[充电状态修正](src/debian/maintenance/power/pmi8998-m1892-charge-status-readback.patch)
  按此顺序叠加到 M1892 内核，适用于自行构建内核的用户。
- **恢复**：[启动文件系统检查组件](src/debian/scripts/build-initramfs-fsck-runtime.sh)与
  [只调整检查流程的 Boot 派生器](src/debian/scripts/derive-filesystem-check-boot.py)
  使用版本配套的恢复、启动及模块输入。

例如在源码根目录运行（`INPUTS` 指向解压后的 `upstream/`，`OUT` 是原生 Linux
文件系统上已经创建的输出父目录，两个值都使用绝对路径）：

```sh
sh src/debian/scripts/rebuild-modemmanager-component.sh "$INPUTS/modemmanager-d776ea3.tar.gz" "$OUT/modemmanager"
sh src/debian/scripts/build-stage5-spacebar.sh /path/to/debian-arm64-base.tar "$INPUTS/spacebar-ba754af.tar.gz" "$OUT/spacebar"
sh src/debian/scripts/build-vowifi-receive-component.sh "$INPUTS/ims-go-aa8ca85-sms-source.tar.gz" "$OUT/ims"
sh src/debian/scripts/build-drkonqi-pickup.sh "$OUT/drkonqi"
```

每个组件使用新的输出子目录。Spacebar 的 Debian base tar 旁放置同名 `.sha256`
校验文件。ModemManager 和 DrKonqi 在 ARM64 Debian 上构建。

共享内核、设备树和构建器在 `src/public-release/`。Debian 首次安装仍使用版本配套的
完整 ZIP，厂商固件由安装器从目标手机的原厂分区本地读取。

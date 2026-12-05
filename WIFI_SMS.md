# 通信组件与 Wi‑Fi 短信

简体中文 | [English](WIFI_SMS_EN.md)

这是进阶配置，适合正在运行本分支 Debian 13、且已独立启用并验证物理卡槽 2 的
M1892 机主。组件包包含 ARM64 的 ModemManager、Spacebar 守护程序及 IMS 接入程序，
以及相应的 systemd 配置。选择开启后，德国 O2 副卡的 Wi‑Fi 文本短信和蜂窝短信共用
Spacebar 收件箱。

## 准备

1. 从[维护发布页](https://github.com/NoobMaster233/meizu-m1892-mainline-linux/releases/tag/debian13-2026.12-preview.2)下载 `m1892-debian13-comms-2026.12-arm64.tar.gz`
   和 `SHA256SUMS`。运行 `sha256sum -c --ignore-missing SHA256SUMS`，看到此压缩包
   校验为 `OK` 后解压。以下 `bin/` 和 `config/` 均是解压目录中的路径。
2. 确认德国 O2 SIM（运营商代码 `262/03`）已在物理卡槽 2 启用，套餐已开通
   Wi‑Fi SMS。这个接入只接收文本短信。
   主卡使用现有连接，副卡保持关闭蜂窝数据与漫游。若已安装订阅工具，可直接执行
   `sudo /usr/libexec/m1892/qmi-subscriptions --live-data-settings`。结果中
   `dsd_subscription=2` 的 `data_service_enabled` 与 `data_roaming_enabled` 均为
   `0` 时再继续。订阅工具的安装仅添加工具和停用状态的策略单元，槽 2 须预先准备好。
3. 建立 root 所有、权限 `0700` 的 `/etc/m1892/vowifi-receive/`，以
   `config/o2-de-carrier-candidate.json` 为模板放置 `ims.json`。在唯一的运营商条目
   里填写 `iccidPrefix`：自己副卡的**完整 ICCID**，用 JSON 字符串表示，保留 18–22
   位数字，去掉读卡时可能显示的尾部填充字母 F。用 `config/empty-entitlement-catalog.json`
   作为 `wfc.json`，该文件的值为 `[]`。两份文件都由 root 保管，权限 `0600`。
   ICCID 只保留在手机上。

若需要构建订阅工具，在装有 `build-essential`、`pkg-config`、`libqmi-glib-dev`、
`libqrtr-glib-dev` 和 `libglib2.0-dev` 的 ARM64 Debian 13 环境中，从本分支的源码
根目录运行。这里的输出目录须是原生 ext4 上的新目录：

```sh
sh src/debian/scripts/build-secondary-receive-only-package.sh "$PWD/m1892-secondary-build"
```

把生成的 `m1892-secondary-receive-only.deb` 传到手机，用
`sudo apt install ./m1892-secondary-receive-only.deb` 安装，然后按上面的步骤读回槽 2。

## 安装与启用

请从手机本地终端操作，先保留现有同名程序和配置以便回退。记下主卡的
`m1892-81voltd.service`、`m1892-qcom-imsd.service` 中哪些正在运行。
把 `bin/` 中三个文件安装到 `/usr/libexec/m1892/`
（root 所有、权限 `0755`）。按下表放置 `config/` 中的文件（权限 `0644`）：

| 文件 | 目标目录 |
| --- | --- |
| `m1892-iwlan-sms.conf` | `/etc/tmpfiles.d/` |
| `30-m1892-iwlan-sms.conf` | `/etc/systemd/system/ModemManager.service.d/` |
| `20-m1892-spacebar-iwlan.conf` | `/etc/systemd/user/app-org.kde.spacebar.daemon@autostart.service.d/` |
| `m1892-vowifi-receive.service` | `/etc/systemd/system/` |
| `20-spacebar-bridge.conf` | `/etc/systemd/system/m1892-vowifi-receive.service.d/` |

执行 `sudo systemd-tmpfiles --create m1892-iwlan-sms.conf` 建立私有收件队列。
没有通话时，用 `sudo systemctl daemon-reload` 重载系统单元，重启
`ModemManager.service`，恢复上一步记下的主卡服务，然后运行
`systemctl --user daemon-reload` 并重启
`app-org.kde.spacebar.daemon@autostart.service`。最后运行
`sudo systemctl enable --now m1892-vowifi-receive.service`。
用 `sudo journalctl -u m1892-vowifi-receive.service -b` 查看注册状态。
日志出现 `Wi-Fi SMS receiver registered on Wi-Fi only` 表示接入已经就绪；有短信
到达时，直接在「短信」应用查看。

## 暂停或回退

用 `sudo systemctl disable --now m1892-vowifi-receive.service` 关闭 Wi‑Fi 收件。只回退
通信组件时，先让 Spacebar 收完队列中已有的短信，或保留队列供之后恢复。再撤下本次添加
的服务覆盖及服务文件，恢复安装前备份的同名二进制与配置；本次才新建的文件可移除。
重载系统和用户单元，再重启 ModemManager 与 Spacebar 用户服务，恢复原先运行的
主卡服务。私有配置和队列可留作恢复，Spacebar 的短信数据保持原位。

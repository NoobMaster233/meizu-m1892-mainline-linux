# 12 月维护更新：怎么装

简体中文 | [English](MAINTENANCE_EN.md)

在[发布页](https://github.com/NoobMaster233/meizu-m1892-mainline-linux/releases/tag/debian13-2026.12-preview.3)选你需要的文件：

| 想做什么 | 下载 |
| --- | --- |
| 更新桌面的崩溃报告收集程序 | `m1892-drkonqi-pickup_6.3.4-1m1892.1_arm64.deb` |
| 按自己的 SIM 和运营商使用 Wi‑Fi 短信 | `m1892-debian13-wifi-sms-2026.12-preview.3-arm64.tar.gz` · [配置步骤](WIFI_SMS.md) |
| 重建这些组件，或适配内核、充电与恢复 | `m1892-debian13-component-sources-2026.12.tar.gz` · [构建说明](BUILD.md) |

需要按自己的 SIM 配置 Wi‑Fi 短信时，查看[通用收件源码与配置](WIFI_SMS.md)。

第一次刷机请走[完整安装流程](PACKAGE_INSTALL.md)。上表是给已经运行
Debian 13 + Plasma Mobile 的 M1892 使用的维护组件。

## 桌面维护包

下载 `.deb` 和同一发布页的 `SHA256SUMS`，在下载目录打开手机终端：

```sh
sha256sum -c --ignore-missing SHA256SUMS
```

看到对应 `.deb` 的校验结果为 `OK` 后，再执行安装：

```sh
sudo apt install ./m1892-drkonqi-pickup_6.3.4-1m1892.1_arm64.deb &&
  systemctl --user daemon-reload
```

下一次登录桌面时会采用新的启动收集程序。
想恢复系统自带的收集程序，运行 `sudo apt remove m1892-drkonqi-pickup`，再用当前
普通用户运行 `systemctl --user daemon-reload` 并重新登录。
账户、文件、短信和 Boot 保持原样。

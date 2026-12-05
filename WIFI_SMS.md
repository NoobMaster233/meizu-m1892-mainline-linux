# Wi‑Fi 短信：配置你自己的 SIM

简体中文 | [English](WIFI_SMS_EN.md)

普通蜂窝短信继续使用 Spacebar。可选的 Wi‑Fi 收件组件把文本短信送进同一收件箱，使用
同样的通知和长短信拼接。服务默认关闭；启用它也不会切换 eSIM、选择默认数据卡或修改漫游。

## 选择卡槽和运营商

服务一次接收一张已启用的 SIM。机主选择物理卡槽 **1 或 2**，程序读回对应的逻辑订阅，
核对后才连接运营商。使用自己已开通 Wi‑Fi 短信的 SIM 和适用的 IMS 配置。

在手机上准备 root 所有、权限 `0700` 的 `/etc/m1892/wifi-sms/`。按下表把示例复制
进去，填写真实值；两个文件的权限都是 `0600`：

| 文件 | 填写什么 |
| --- | --- |
| `service.json`（[示例](src/debian/userspace/vowifi/service.example.json)） | 把 `slot` 填为 1 或 2。运营商需要仅 IPv4 时，把 `ipv4Only` 设为 `true`。需要绑定某张卡时，可在本地填写该卡 ICCID。 |
| `ims.json`（[示例](src/debian/userspace/vowifi/ims.example.json)） | 使用所选 SIM 的 MCC、MNC、运营商 ePDG 域名和对应的 IMS 配置。 |

用 `sudo /usr/libexec/m1892/ims-wifi-sms -check-wifi-sms-config -carrier-config-dir /etc/m1892/wifi-sms`
检查配置格式。这个检查不会访问基带，也不会发起注册。运行时使用系统 DNS，IMS 连接走
Wi‑Fi。移动数据和漫游仍由系统设置管理。

## 部署组件

从[发布页](https://github.com/NoobMaster233/meizu-m1892-mainline-linux/releases/tag/debian13-2026.12-preview.3)下载 `m1892-debian13-wifi-sms-2026.12-preview.3-arm64.tar.gz` 和 `SHA256SUMS`。用
`sha256sum -c --ignore-missing SHA256SUMS` 确认这个文件为 OK，再解压；三个程序在
`bin/`，沿用的配置样例在 `config/`。也可按[构建说明](BUILD.md#重建维护组件)生成。
备份原有同名文件，在没有
通话时从手机本机终端操作。旧的 Wi‑Fi 短信试验服务只保留一个启用入口。

| 构建产物 | 安装路径 |
| --- | --- |
| ModemManager | `/usr/libexec/m1892/ModemManager-wifi-sms` |
| Spacebar 守护程序 | `/usr/libexec/m1892/spacebar-daemon-wifi-sms` |
| IMS 程序（包内 `ims-wifi-sms`，源码构建名 `ims-vowifi`） | `/usr/libexec/m1892/ims-wifi-sms` |

程序均由 root 所有，权限 `0755`。将 [systemd 配置](src/debian/userspace/vowifi/)
按下面的目录安装（权限 `0644`）：

- `m1892-iwlan-sms.conf` 放进 `/etc/tmpfiles.d/`，用
  `sudo systemd-tmpfiles --create m1892-iwlan-sms.conf` 创建私有队列。
- `30-m1892-iwlan-sms.conf` 放进 `/etc/systemd/system/ModemManager.service.d/`；
  `20-m1892-spacebar-iwlan.conf` 放进
  `/etc/systemd/user/app-org.kde.spacebar.daemon@autostart.service.d/`。
- `m1892-wifi-sms.service` 放进 `/etc/systemd/system/`。重载系统和用户单元、
  重启 ModemManager 和 Spacebar 守护程序；恢复此前在运行的蜂窝 IMS 服务。
  先确认普通短信和网络仍可使用，再用 `sudo systemctl start m1892-wifi-sms.service`。

用 `sudo journalctl -b -u m1892-wifi-sms.service` 看注册状态。收到 Wi‑Fi 文本短信时，
直接打开 Spacebar 查看。需要开机启动时再显式执行 `sudo systemctl enable m1892-wifi-sms.service`。

暂停用 `sudo systemctl disable --now m1892-wifi-sms.service`。回退时撤下本次服务覆盖，
恢复原有文件，再重载并重启标准短信组件。已收短信和待处理队列可保持原位。

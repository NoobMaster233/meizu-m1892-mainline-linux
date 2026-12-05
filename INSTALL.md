# 安装与恢复

简体中文 | [English](INSTALL_EN.md)

已经装好 Debian？请按[维护更新指南](MAINTENANCE.md)更新组件，保留现有系统和数据。
第一次安装请下载[完整安装预发布包](https://github.com/NoobMaster233/meizu-m1892-mainline-linux/releases/tag/debian13-2026.10-preview.1)，使用该发布页的系统 ZIP
和校验文件。完整 ZIP 已通过离线检查；准备好原厂回退文件后，按
[中文安装手册](PACKAGE_INSTALL.md)体验预览：
备份 → 下载及校验 → Fastboot → 运行安装器 → 首次账户设置。
不需要进入源码目录或自行编译；[备份与回退准备](BACKUP.md)说明安装前要保留哪些文件。

完整安装需要已解锁的 M1892，且会清除 userdata。Bootloader 解锁并未包含在本项目中。
必须保留原厂 boot/recovery 和设备唯一数据的离线备份。
GPT、ABL、modem/NV、persist、proinfo、校准分区不属于安装写入范围。

源码中的 Windows 安装器采用独立 RAM 安装环境：校验设备及资产，完整传输 userdata，
写入后读回，检查 ext4，按分区实际容量扩容，再安装配对 Boot/Recovery。
请使用同一个 Release 中的完整 ZIP，不要自行拼装不同来源或版本的镜像。
**不要自行改成通用 `fastboot flash userdata` 流程。**

本包的首次开机流程使用 Calamares 创建用户名及密码，再进入 Plasma 的
语言、时区、网络与显示向导。它不会提供预置个人账户或通用密码。

若正在使用本项目旧系统，请使用与已安装版本配套的恢复说明与回滚产物。
安装过程中不要混用其他版本的 Boot、Recovery、userdata 或校验文件。

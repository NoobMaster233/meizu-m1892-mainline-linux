# 许可证

简体中文 | [English](LICENSES_EN.md)

这是混合许可证源码快照，各文件保留自己的 SPDX、版权和上游许可声明。
项目原创集成脚本未另行声明时使用 MIT，全文位于公开树的
`src/public-release/licenses/MIT.txt`。
Linux 内核与设备树修改使用 GPL-2.0 及文件声明的兼容许可；EDK2 使用
BSD-2-Clause-Patent 及其组件许可。KDE、Mesa、PipeWire、ModemManager、
libqmi、callaudiod、81voltd、qcom-imsd、Gamescope、MangoHud 等遵循各自上游许可。
共享组件的许可正文保存在 `src/public-release/licenses/`，上游来源和固定修订
由对应构建脚本记录。

维护发布提供独立桌面组件和可选 Wi‑Fi 短信组件，桌面包许可在 `.deb` 内的
`/usr/share/doc/m1892-drkonqi-pickup/copyright`。同一发布页的组件源码归档提供固定
上游源码，本分支保留对应补丁、构建脚本与可选通信配置。通信组件包的 `licenses/`
收录对应许可证与声明。

原厂固件由安装器从目标手机本地读取。设备唯一数据、私人配置、游戏、媒体和应用账户
归各自所有者保管。

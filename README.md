# AeroPanel

Windows x64 游戏性能监控工具。浮窗显示实时 FPS、帧时间、平均帧率、1% Low、0.1% Low 和硬件传感器数据。4.0 将分辨率和刷新率自动切换拆为可选插件 **AeroResolutionSwitcher**。

## 下载

| 版本 | 下载 | 适用场景 |
| --- | --- | --- |
| 4.0.0 稳定版 | [Windows 安装程序](https://github.com/Drinkwater10086/aeropanel/releases/download/v4.0.0/AeroPanel-v4.0.0-Setup.exe) · [更新说明](https://github.com/Drinkwater10086/aeropanel/releases/tag/v4.0.0) | 中文安装向导、插件管理、原目录升级 |
| 3.0.23 历史版 | [便携版 ZIP](https://github.com/Drinkwater10086/aeropanel/releases/download/v3.0.23/AeroPanel-v3.0.23-win-x64.zip) | 继续使用内置分辨率切换的 3.x |
| 分辨率插件 1.0.2 | [插件说明](https://github.com/Drinkwater10086/aeropanel/releases/tag/AeroResolutionSwitcher-v1.0.2) | 仅用于 4.0，可在主程序内安装 |

**3.x 首次升级到 4.0 需要手动运行一次安装程序。** 旧更新器只识别 ZIP。已安装 4.0 预览版的用户请分别在主程序和插件中选择稳定版更新。

## 安装与升级

1. 退出游戏，确认桌面分辨率已恢复。已有便携版的用户建议先备份 `AeroPanel.ini` 和 `AeroPanel.ini.rules`。
2. 运行安装程序并确认管理员权限。已有 3.x 的用户请核对安装目录，选择平时启动的 `AeroPanel.exe` 所在文件夹。安装器尝试从正在运行的程序或自启任务识别路径。
3. 按需勾选登录 Windows 后自动启动、桌面快捷方式和分辨率插件。首次迁移已有规则的便携版时会自动安装插件。
4. 启动后，双击托盘图标进入设置。默认用 **Ctrl + Alt + F10** 显示或隐藏浮窗，可在设置中修改。隐藏时暂停帧采集。

4.x 安装版共用一个安装目录和卸载入口。切换渠道在原目录覆盖，保留设置和规则。安装程序不会扫描并删除手动复制到其他目录的便携版。卸载请前往 Windows 设置 → 应用 → 已安装的应用。

## 插件与更新

- **主程序** · 在硬件监控页点击「检查更新」并选择渠道。可用的新安装包通过 SHA-256 校验后执行升级。可用「自启」开关更改登录启动设置。
- **分辨率插件** · 在「插件」页选择稳定版或预览版，点击「一键下载安装」或「检查并更新」。[插件稳定版 v1.0.2](https://github.com/Drinkwater10086/aeropanel/releases/tag/AeroResolutionSwitcher-v1.0.2) 修复游戏启动过程中分辨率被重置后未重新应用的问题。主程序 4.0.0 安装包内置插件为 1.0.1，请在插件页单独更新。卸载无需联网，已保存的规则会保留。操作前请先保存设置，变更后程序会重启。
- **分辨率规则** · 选择游戏本体 EXE、显示器、宽高和刷新率，按需指定恢复模式。启用自动切换后，程序切到后台仍保留游戏模式，退出后恢复。插件稳定版可直接打开「备用恢复规则」，按显示器管理所有游戏共用的备用模式。首选恢复失败后从上到下依次尝试。旧列表自动合并去重，保存在安装目录的 AeroPanel.ini.fallback 中。建议先用「检查模式」和「试用 15 秒」。
- **下载网络** · 优先通过 GitProxy 下载，失败后尝试 GitHub 直连。GitHub API 不可用时会尝试通过 GitProxy 或 jsDelivr 获取签名索引。代理可用性和缓存更新速度取决于网络环境。

## 采集与故障排查

启动时尝试使用 MSI Afterburner 的共享数据和独立 CPU 电压助手。共享数据不可用时由 LibreHardwareMonitor 采集。部分 CPU 和主板传感器需要 PawnIO，可点击「检查依赖」。硬件支持因型号而异。

帧率由 PresentMon 和 Windows 事件跟踪采集。请先启动 AeroPanel，再进入游戏。出现 N/A 时请检查浮窗、采集权限、目标 PID 和 `AeroPanel.log`。浏览器呈现帧率可能与视频源帧率不同。独占全屏可能遮挡浮窗。

发现 `display-recovery.bin` 时，先在分辨率页恢复桌面模式，再安装、更新或卸载。不要直接删除恢复记录。

## 开发与验证

[构建和打包](10-aeropanel/README.md) · [本版变更](10-aeropanel/RELEASE-NOTES.md) · [测试记录](10-aeropanel/TESTING.md)

主程序 4.0 与插件 1.0.2 通过 144 项回归检查。安装与渠道切换使用本机隔离安装标识和本地 HTTP 服务测试。历史版本目录 01–09 与原仓库 `delta_restiming` 的提交记录保留。

## 来源与第三方许可

分辨率板块依据本仓库 09 版本需求独立实现，保留历史版本供参考。PresentMon 的 MIT 许可证见 [PresentMon-LICENSE.txt](10-aeropanel/PresentMon-LICENSE.txt)，同时内嵌于 EXE。内嵌字节数组位于 `src/CapturePayload.h`，运行时逐字节校验后复用。

历史目录和当前项目未添加新的项目许可证；PresentMon 许可仅适用于该第三方组件。

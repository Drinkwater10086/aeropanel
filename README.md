AeroPanel 4.2.0 / AeroProcessManager 1.1.0 稳定版

保留插件测试版布局。配置控件按安装状态和所选插件创建，切换后销毁旧控件，未安装插件只显示目录介绍和安装入口。卸载按文件归属清理，保留主程序共用后端和用户规则。
后台进程管理器延迟创建界面，先按程序名筛选再校验完整路径。帧格和系统优化缓存未匹配前台进程五秒，减少重复查询，修改配置时清除缓存。
已安装进程管理器随主程序安装程序同步升级至1.1.0。未安装用户可通过插件页单独下载。
193项回归通过，另通过独立路径规则应用、恢复和持久化检查。60秒同配置后台对比，AeroPanel全部模块（不含Afterburner）CPU时间从21.09降至9.89ms/s，工作集64.56至66.45MiB，私有内存18.36至18.82MiB。单轮后台测试，尚未验证游戏性能收益。
4.x用户检查更新选择稳定版即可原位升级。3.x用户需手动运行安装程序。原四插件不需要重复更新。


AeroPanel 4.1.2 / AeroProcessManager 1.0.1

修复已启用的进程规则仅手动打开管理器后生效的问题。AeroPanel 后台运行时自动启动规则监听，关闭管理器窗口只隐藏界面，主程序退出后管理器恢复原值并结束。插件更新和卸载使用明确的退出命令，等待恢复完成。管理器仍是单实例，规则路径保留。
4.1.2 安装程序同时更新已安装的进程管理器至 1.0.1，无需用户分别更新两个组件。未安装此插件的用户可在插件页下载安装。
回归测试 156 项通过，独立后台监听及父进程退出恢复验证通过。


# AeroPanel

Windows x64 游戏性能监控工具。浮窗显示实时 FPS、帧时间、平均帧率、1% Low、0.1% Low 和硬件传感器数据。4.1 支持四种可选插件的独立安装、更新和卸载。

## 下载

| 版本 | 下载 | 适用场景 |
| --- | --- | --- |
| 4.1.1 稳定版 | [Windows 安装程序](https://github.com/Drinkwater10086/aeropanel/releases/download/v4.2.0/AeroPanel-v4.2.0-Setup.exe) · [更新说明](https://github.com/Drinkwater10086/aeropanel/releases/tag/v4.2.0) | 中文安装向导、插件管理、原目录升级 |
| 3.0.23 历史版 | [便携版 ZIP](https://github.com/Drinkwater10086/aeropanel/releases/download/v3.0.23/AeroPanel-v3.0.23-win-x64.zip) | 继续使用内置分辨率切换的 3.x |
| 分辨率插件 1.0.2 | [插件说明](https://github.com/Drinkwater10086/aeropanel/releases/tag/AeroResolutionSwitcher-v1.0.2) | 用于 4.x，可在主程序内安装 |

**3.x 首次升级到 4.0 需要手动运行一次安装程序。** 旧更新器只识别 ZIP。已安装 4.0 预览版的用户请分别在主程序和插件中选择稳定版更新。

## 安装与升级

1. 退出游戏，确认桌面分辨率已恢复。已有便携版的用户建议先备份 `AeroPanel.ini` 和 `AeroPanel.ini.rules`。
2. 运行安装程序并确认管理员权限。已有 3.x 的用户请核对安装目录，选择平时启动的 `AeroPanel.exe` 所在文件夹。安装器尝试从正在运行的程序或自启任务识别路径。
3. 按需勾选登录 Windows 后自动启动、桌面快捷方式和分辨率插件。首次迁移已有规则的便携版时会自动安装插件。
4. 启动后，双击托盘图标进入设置。默认用 **Ctrl + Alt + F10** 显示或隐藏浮窗，可在设置中修改。隐藏时暂停帧采集。

4.x 安装版共用一个安装目录和卸载入口。切换渠道在原目录覆盖，保留设置和规则。安装程序不会扫描并删除手动复制到其他目录的便携版。卸载请前往 Windows 设置 → 应用 → 已安装的应用。

## 四个可选插件

在 **设置 → 插件** 顶部选择插件，再选渠道。首次点击「一键下载安装」，已安装时点击「检查并更新」。三个新插件首发仅提供稳定版。卸载不需要联网，AeroPanel 保留配置。操作会重启主程序，请先保存设置并退出游戏。

帧格和系统优化共用一个游戏本体路径，各项默认关闭。锁帧单独选择目标。分辨率切换使用自己的多条规则。

### [AeroResolutionSwitcher](https://github.com/Drinkwater10086/aeropanel/releases/tag/AeroResolutionSwitcher-v1.0.2)

分辨率切换｜为游戏本体 EXE 设置显示器、分辨率和刷新率。游戏切到后台仍保持目标模式，退出后按规则恢复。可配置多模显示器的备用恢复列表，建议先试用 15 秒。

### [AeroFrame](https://github.com/Drinkwater10086/aeropanel/releases/tag/AeroFrame-v1.0.0)

帧格｜选择游戏本体 EXE 并勾选优先级。游戏在前台且原优先级为普通时，临时提升到高于正常，切出时尝试恢复。受保护进程可能拒绝修改。此插件不锁帧，也不保证提升 FPS。

### [AeroSystemOptimize](https://github.com/Drinkwater10086/aeropanel/releases/tag/AeroSystemOptimize-v1.0.0)

系统优化｜选定游戏在前台时，可分别关闭该进程的执行速度节流和系统指针加速，切出后尝试恢复。关闭节流可能增加耗电。鼠标选项影响整个桌面，使用原始输入的游戏可能不受影响，强制结束后请检查系统鼠标设置。

### [AeroFrameLimiter](https://github.com/Drinkwater10086/aeropanel/releases/tag/AeroFrameLimiter-v1.0.0)

锁帧｜点击「锁帧设置」选择全局或 EXE。NVIDIA 驱动支持整数上限，无需 RTSS 常驻。已安装 RTSS 的用户可使用 Async、Front Edge Sync、Back Edge Sync、NVIDIA Reflex，支持三位小数，需运行 RTSS。Reflex 需兼容的 NVIDIA GPU 和 DX11/12 游戏。避免同时启用两种限帧。设置按程序名或驱动配置共享，卸载不会清除上限，如需关闭请先在对应区域保存 0。

## 插件与更新

- **主程序** · 在硬件监控页点击「检查更新」并选择渠道。可用的新安装包通过 SHA-256 校验后执行升级。可用「自启」开关更改登录启动设置。
- **分辨率插件** · 在「插件」页选择稳定版或预览版，点击「一键下载安装」或「检查并更新」。[插件稳定版 v1.0.2](https://github.com/Drinkwater10086/aeropanel/releases/tag/AeroResolutionSwitcher-v1.0.2) 修复游戏启动过程中分辨率被重置后未重新应用的问题。4.1.1 安装向导可选装分辨率插件 1.0.2。卸载无需联网，已保存的规则会保留。操作前请先保存设置，变更后程序会重启。
- **分辨率规则** · 选择游戏本体 EXE、显示器、宽高和刷新率，按需指定恢复模式。启用自动切换后，程序切到后台仍保留游戏模式，退出后恢复。插件稳定版可直接打开「备用恢复规则」，按显示器管理所有游戏共用的备用模式。首选恢复失败后从上到下依次尝试。旧列表自动合并去重，保存在安装目录的 AeroPanel.ini.fallback 中。建议先用「检查模式」和「试用 15 秒」。
- **下载网络** · 优先通过 GitProxy 下载，失败后尝试 GitHub 直连。GitHub API 不可用时会尝试通过 GitProxy 或 jsDelivr 获取签名索引。代理可用性和缓存更新速度取决于网络环境。

## 采集与故障排查

启动时尝试使用 MSI Afterburner 的共享数据和独立 CPU 电压助手。共享数据不可用时由 LibreHardwareMonitor 采集。部分 CPU 和主板传感器需要 PawnIO，可点击「检查依赖」。硬件支持因型号而异。

帧率由 PresentMon 和 Windows 事件跟踪采集。请先启动 AeroPanel，再进入游戏。出现 N/A 时请检查浮窗、采集权限、目标 PID 和 `AeroPanel.log`。浏览器呈现帧率可能与视频源帧率不同。独占全屏可能遮挡浮窗。

发现 `display-recovery.bin` 时，先在分辨率页恢复桌面模式，再安装、更新或卸载。不要直接删除恢复记录。

## 开发与验证

[构建和打包](10-aeropanel/README.md) · [本版变更](10-aeropanel/RELEASE-NOTES.md) · [测试记录](10-aeropanel/TESTING.md)

主程序 4.1.1 通过 156 项回归检查。安装与渠道切换使用本机隔离安装标识和本地 HTTP 服务测试。历史版本目录 01–09 与原仓库 `delta_restiming` 的提交记录保留。

## 来源与第三方许可

分辨率板块依据本仓库 09 版本需求独立实现，保留历史版本供参考。PresentMon 的 MIT 许可证见 [PresentMon-LICENSE.txt](10-aeropanel/PresentMon-LICENSE.txt)，同时内嵌于 EXE。内嵌字节数组位于 `src/CapturePayload.h`，运行时逐字节校验后复用。

历史目录和当前项目未添加新的项目许可证；PresentMon 许可仅适用于该第三方组件。

## 进程管理插件

AeroPanel 4.1.1 稳定版

新增进程管理与核心分配插件，支持完整 EXE 路径规则、优先级、逻辑核心选择及恢复原值。主程序插件页支持五个插件独立安装、更新、卸载。管理器运行期间监听规则，关闭窗口恢复本次修改。暂不支持多处理器组。

4.0.x 和 4.1.0 用户可在检查更新中选择稳定版直接原位升级，保留规则。3.x 旧更新器使用 ZIP，与 4.x 安装包格式不同，请运行安装程序升级。原四插件无需重复下载。


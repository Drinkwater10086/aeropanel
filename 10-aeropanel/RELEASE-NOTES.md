# AeroPanel 4.1.0

插件管理页增加选择框、版本状态和使用说明。各插件独立更新，原分辨率插件继续使用 1.0.2。已安装 4.0 的用户可在主程序选择稳定版更新。3.x 用户请运行安装程序。

156 项回归检查通过，已验证隔离升级和离线插件生命周期。锁帧模式通过模拟读写与本机只读检查，尚未实测游戏帧时间。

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

# AeroPanel v4.0.0

[下载 Windows x64 安装程序](https://github.com/Drinkwater10086/aeropanel/releases/download/v4.0.0/AeroPanel-v4.0.0-Setup.exe)

- 新增中文安装向导，可选择开机自启、桌面快捷方式和分辨率插件。后续升级共用同一安装目录。
- 帧率与硬件监控保留在主程序，分辨率和刷新率切换独立为 AeroResolutionSwitcher。插件支持单独安装、更新和离线卸载。
- 提供稳定版与预览版选择。主程序和分辨率插件现已同步发布正式版。分辨率插件默认使用稳定渠道。
- 可选插件 v1.0.1 新增按显示器共享的独立备用恢复列表，自动合并旧规则并去重。已安装插件的用户请在「插件」页单独选择稳定版更新。
- 设置窗口改为纯深色，保留银狼图标，移除背景图片。
- 下载优先使用 GitProxy，包文件校验 SHA-256，备用索引校验 RSA 签名。

**3.x 用户请手动运行安装程序**，先退出游戏并恢复桌面分辨率，备份配置和规则，核对原安装路径。安装程序需要管理员权限。安装包未使用 Authenticode 签名，可用随附的 SHA256SUMS 文件核对下载。

本版通过 139 项回归检查，使用隔离安装目录验证首次安装、覆盖安装、渠道互换、规则保留和卸载。真实游戏与不同硬件平台的兼容性仍需持续验证。

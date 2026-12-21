AeroPanel 4.2.2 / AeroProcessManager 1.1.2 稳定版

修复进程管理规则手动覆盖时暂停其他规则、自动规则与手动设置分开保存原始值导致恢复错误的问题。管理器现可由 AeroPanel 接管已运行的独立实例，退出主程序时恢复并关闭。规则保存与替换现在检查写入结果，失败时保留原文件并显示错误。

193 项主程序回归和 119 项进程管理专项断言通过。集成检查验证已运行管理器接管与主程序退出恢复。短时后台基准的 CPU 时间增加约 0.5 至 1.1 ms/s；工作集和私有内存变化低于测量波动，未观察到句柄增长。该微型基准未验证游戏帧率影响。

已安装 AeroProcessManager 会随本安装包升级到 1.1.2；可单独更新管理插件。其他插件版本不变。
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


# AeroPanel 4.1.0 构建与维护

使用和构建说明见 [仓库首页](../README.md)。当前目录包含原生 C++ 源码、PresentMon 2.3.1 内嵌数据及许可、安装向导、156 项回归测试与匿名化的帧事件回放样本。发行二进制在 GitHub Releases 下载。

主程序：`.build/AeroPanel.exe`。测试程序：`.build/SuiteTests.exe`，结果：`.build/test-results.txt`。

测试程序的 `--live-display` 是显式实屏测试，会改变主屏模式并恢复，同时启动延迟恢复保护；默认构建测试不执行该项。请先保存工作再手动使用。`--restore-guard` 与 `--probe-child` 为内部测试参数。


### 图形 API 标签

通过设备创建事件的实际调用栈识别 D3D9、D3D10、D3D11、D3D12、OpenGL 和 Vulkan。建议先启动 AeroPanel，再启动游戏。托盘菜单的「增强 API 识别（管理员）」会保存选项，并只为检测模块请求管理员权限；Windows 可能显示 UAC。权限不足、缺少调用栈或游戏已经运行时，仍可能只能显示 DXGI 或 FPS。多 API 路径显示组合标签。详见 TESTING.md 中的实际测试范围。

### 帧率采集路径

| 图形接口 | 首选 | 备用 |
|---|---|---|
| D3D9 / D3D9Ex | PresentMon | Windows D3D9 Present 开始事件（1） |
| D3D10 / D3D11 / D3D12 | PresentMon | Windows DXGI Present 开始事件（42、178） |
| OpenGL / Vulkan | PresentMon | 没有独立备用采集，系统事件不可用时保留 N/A |
| Windows 桌面 | 前台进程呈现事件 | 无有效样本时显示 N/A |

Direct3D 备用采集按前台进程或指定 PID 筛选，分别处理各交换链和事件版本，避免重复计算。统计口径是画面提交间隔。CS2 和《地平线 4》已实测详细 DXGI 事件；旧 DXGI 和 D3D9 路径仍需逐游戏确认。没有向游戏注入代码。

### 硬件采集器构建

使用 .NET 10 SDK、Windows x64 C++ 构建工具和 Windows SDK。在本目录运行：

```powershell
dotnet publish src/BoardVoltage.csproj -c Release -r win-x64 -p:PublishAot=true -p:UseAppHost=true -o .build/board-voltage
```

把输出中的 BoardVoltage.exe、libMonoPosixHelper.dll 和 MonoPosixHelper.dll 放到 AeroPanel.exe 同级目录下的 runtime/board-voltage/。运行时需要 LibreHardwareMonitor 所用的 PawnIO 驱动才能访问相关硬件。CPU Vcore 当前仅映射到已验证的 GIGABYTE B650M AORUS ELITE AX ICE 的 IT8689E Voltage #1。发布包不含驱动安装器。

快捷键可通过 AeroPanel.ini 的 [Hotkey] 节配置，Key=121 表示 F10，Modifiers=3 表示 Ctrl + Alt。修饰键掩码为 Alt=1、Ctrl=2、Shift=4、Win=8。
## 环境检查与安装

在 AeroPanel 安装目录打开 PowerShell，运行：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\Check-Environment.ps1
```

检查结果会显示当前终端的帧采集权限以及 PawnIO 驱动的注册状态。若 AeroPanel 和终端使用不同权限启动，以 AeroPanel 的日志为准。检查只读取状态。

可加 `-OpenPawnIODownload` 打开官方下载页。下载后，将 `-PawnIOInstaller "安装器的完整路径"` 加到上述命令末尾，脚本验证安装器签名并打开安装向导，Windows 会请求管理员授权。安装后重启 AeroPanel。CPU 和主板仍需有对应的传感器支持。

## 主程序与安装包构建

在 Windows x64 下使用 Zig 0.15.2、Inno Setup 6.7.4 和 PowerShell。先按上文构建硬件采集器，在运行时根目录下准备 runtime\board-voltage 和 licenses，后者包含 .NET 及 LibreHardwareMonitor 的许可和第三方声明。

    .\build.ps1 -Tests
    .\build.ps1
    .\Package-Setup.ps1 -RuntimeRoot .\staging -Tag v4.1.0 -Compiler 'C:\Program Files (x86)\Inno Setup 6\ISCC.exe'

构建会生成主程序安装向导和独立插件 ZIP。中文语言文件首次打包时下载并核对 SHA-256。-Smoke 使用隔离的安装标识和自启测试标记，仅供测试。不得将 SandboxSetup 测试包上传至 Release。

3.x 首次升级需手动运行安装向导。4.x 在同一路径更新，登录自启由安装向导或主程序「自启」开关控制。只检查版本可运行以下命令。

    powershell -NoProfile -ExecutionPolicy Bypass -File .\Start-AeroPanel.ps1 -CheckOnly -Channel Stable

### 插件管理

在设置 → 插件中选择稳定版或预览版，点击「一键下载安装」。已安装时可检查更新或卸载。变更后程序重启，规则保留。显示模式未恢复时先恢复再操作。DLL 与主进程使用相同的 x86 ABI，发行包面向 Windows x64。

主程序与插件共用 GitHub API、GitProxy 和直连下载流程。API 不可用时，经 GitProxy 或 jsDelivr 获取带 RSA 签名的 channels.json。下载包须通过 SHA-256 校验。卸载不访问网络。可将签名索引和插件 ZIP 一起放在主程序旁的 Offline 目录供首次离线安装。

发布时先运行 Package-Switcher.ps1 -Version 版本号，按 AeroResolutionSwitcher-v版本号 创建独立 Release。插件稳定版不要设为 Latest，预览版标记为 Pre-release。用 Sign-Channels.ps1 -Packages 发行包路径数组 -KeyFile 私钥文件 生成索引，涵盖两个组件各渠道的当前包，将 channels.json 提交到 main 的 10-aeropanel 目录。私钥不可放入仓库或发行包。

## 4.1 插件打包

运行 build.ps1 后使用 Package-Plugins.ps1 打包帧格、系统优化和锁帧。分辨率插件继续由 Package-Switcher.ps1 打包。每个 ZIP 包含一个同名 DLL 和 plugin.json。安装时按组件分别保存元数据。签名清单需列出所有在线渠道的实际发布包。锁帧使用 NVIDIA NVAPI DRS 声明子集，许可见 src/NVIDIA-DRS.txt。

## 进程管理插件（本地测试版）

AeroProcessManager 是按需启动的 64 位插件程序，由插件页下载、检查更新和卸载。管理器运行期间每秒匹配已启用的完整 EXE 路径规则。关闭管理器时恢复其本次修改。规则保存在 Plugins/ProcessRules.ini，卸载保留该文件。已提供物理核心和逻辑线程显示、六档手动优先级、多条规则和核心分配。自动规则不使用实时优先级。多处理器组暂不支持修改。当前尚未复用主程序的进程监听。


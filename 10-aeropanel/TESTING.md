## 4.2.6 stable · 2027-01-01

默认图表范围包含 FPS、Display Frametime 及全部 27 项 Timing 指标；硬件默认保持数值显示。沿用已有图表形式、刷新间隔和每项 60 个历史采样的上限。缺失样本保持 N/A 并断线，不补零；不添加采集器或额外 ETW 选项。27 项延迟全部选中时，历史样本本体上限为 6480 字节，不含容器和绘图表面；关闭图表或隐藏 OSD 时不追加历史。

新增回归覆盖全部指标的历史采样、缺值、选项隔离、默认范围、滚动末尾、关闭及隐藏，以及 Windows GDI 实际离屏曲线渲染。251 项主程序回归通过，进程管理器专项零失败，预览及稳定构建成功。实际游戏中的延迟数据可用性和整机 CPU 占用仍需实测。

离屏绘图微基准：700×420 位图，GPU/CPU/RAM 数值、FPS、PC Latency，旧版与新版各 3 轮，每轮 2000 次重绘并 GdiFlush。Ryzen 7 9700X 上进程 CPU 时间中位数为 0.891 → 0.914 ms/次，差值约 0.023 ms/次。该合成绘图测试不含采集器、窗口合成或游戏负载。

隔离安装：4.2.5 稳定版和 4.2.5-preview.1 升级到 4.2.6 均通过；验证插件二进制、清单、配置及规则保留、恢复记录保护与卸载。

## 4.2.5 stable · 2027-01-01

- Stable build: 240 Windows main checks passed; process manager review tests reported zero failures. UI labels, frame cache wrap/growth/expiry, PC latency schema and capture cleanup included in the suite.
- `tests/FramePerfBench.cpp` / `FramePerfBench.md`: synthetic 12.8 million-row parser replay, not game performance.
- Installer `tests/StableSetup.ps1`: fresh install, preview-to-stable of the same numeric version, recovery guard, optional plugin binary and manifest, manager upgrade, settings/rules preservation, exact-DLL-only missing manifest repair, unknown/pre-release plugin preservation, and isolated uninstall passed. An incorrect same-version plugin ZIP was rejected by the signed catalog check.
- On the previously installed 4.2.5-preview.1 with hardware monitoring, FPS and PC Latency selected, a 60-second desktop sample of the AeroPanel process set averaged 0.042% normalized CPU (Afterburner separate). A second 60-second sample including the three associated console hosts averaged 0.034%, peak one-second 0.193%, private commit 43.76 MiB; shared Afterburner was 0.0176% in the second sample (0.109% in the first). PC Latency needs game instrumentation; selecting it is not evidence that a compatible game emitted samples. These measurements do not certify every game, instantaneous CPU load, or the new stable executable. No Lite mode was added.

## 4.0.0-preview.1

- 127 项回归检查通过，包括原生 DLL 接口、规则表、增删规则及窗口资源释放。
- tests/Setup.ps1 使用两份 SandboxSetup 测试安装包，验证重复安装限制、恢复保护、配置保留和卸载。安装器测试使用自启标记，tests/StartupTask.ps1 另用独立的管理员计划任务验证启用、状态查询、重复启用和关闭。
- tests/http_setup.py 使用回环 HTTP 服务传输隔离版安装包和插件 ZIP，验证双向更新以及卸载后的插件不被重新安装。测试用稳定安装包和预览安装包采用同一构建，仅渠道标记不同。
- tests/PluginUpdates.ps1 模拟 GitHub 无法访问、签名错误及下载损坏。离线卸载保留规则。

以下为历史版本记录。

# 测试与性能报告

日期：2026-11-19。本机 Windows，16 个逻辑处理器。测试都在独立工作区完成。

## 功能验证

- 62 项回归检查通过，失败 0 项，逐项结果见 test-results.txt。
- 真实主屏切换：3840×2160@240Hz → 2880×2160@240Hz → 3840×2160@240Hz。原刷新率和模式恢复，恢复记录已清理；测试额外启动了 10 秒恢复保护进程。
- Steam、官方启动器、WeGame 的提前触发/游戏退出/启动器保留行为使用状态机测试。
- 通用程序使用真实自建 EXE 测试了中文目录、同名不同路径、多个匹配实例、目标退出，以及运行中更换目标后延迟生效；显示动作在这些进程场景中使用隔离模拟接口。
- 模拟显示动作还覆盖驱动拒绝、保存恢复记录、切换失败回滚、恢复失败保留记录、损坏记录拒绝、试用超时和正常退出恢复。
- 登录自启的创建、目标检查、删除使用测试目录中的快捷方式，不在测试中操作真实启动目录。
- 同一设置窗口的两板块显隐、窗口字体放大、全屏进入/退出和字体资源释放均有自动检查。
- FPS 解析回放了此前从真实三角洲游戏捕获的 CSV，并检查即时帧率、帧时间、无效数据、过期数据和优化后 1% / 0.1% low 与原完整排序结果一致。
- 合并主程序还完成 30 秒实时运行，解析到 1737 个帧间隔；本轮该场景为桌面程序，并未重新完成三种渠道的真实游戏登录、对局、退出全流程。

## 优化内容

1. 两个模块共用原生主进程、托盘、字体和消息循环，去掉独立分辨率进程与脚本后台。
2. 未勾选的虚拟帧统计不再计算；1% low 用部分选择代替完整排序，并复用工作缓冲区。
3. CSV 使用游标解析，每批只移动一次剩余数据；近期帧统计把重复系统时钟读取合并为一次。
4. 分辨率模块关闭时不枚举进程，等待目标时每 2 秒检查，目标活动时每 1 秒检查；只在必要时查询相符名称的完整路径。
5. 显示模式枚举和驱动验证只发生在切换或用户检查时，不在每次后台轮询中执行。
6. 保留三角洲所需的显示事件追踪，未重新加入会让游戏变 N/A 的 no_track_display 参数。

## 资源采样

以下为两个约 12 秒的桌面后台采样。CPU 按整机 16 逻辑处理器归一化。设置窗口关闭；运行时长和缓存状态不同，不是严格控制变量的游戏性能基准。

| 状态 | 进程 | CPU | 驻留内存 MiB | 私有提交 MiB |
|---|---|---:|---:|---:|
| 原来 | SensorPanel.exe | 低于本次计时分辨率 | 18.82 | 3.57 |
| 原来 | PresentMon.exe | 0.016% | 33.87 | 5.88 |
| 原来 | ResolutionSwitcher.exe | 0.033% | 22.42 | 2.89 |
| 合并后 | 合并版主程序（改名前） | 低于本次计时分辨率 | 14.86 | 3.80 |
| 合并后 | PresentMon.exe | 低于本次计时分辨率 | 11.19 | 4.12 |

两个原主程序的私有提交合计约 6.46 MiB，合并主程序约 3.80 MiB，本次快照减少约 41.1%。帧采集器单独列出。驻留内存可能包含共享页面，不能将它们直接相加当成实际物理内存节省量。

## 算法微基准

4096 个帧间隔、2000 次计算：完整排序约 70.136 ms，部分选择约 5.726 ms，约 12.249 倍。两种算法使用同一编译配置和数据，结果一致。这仅代表这一段统计计算，不代表程序整体或游戏 FPS 的倍数提升。

## 限制与证据

主程序仍需 Afterburner 硬件数据和内嵌后展开的 PresentMon 子进程。已有 PresentMon 采集链路曾报告 ETW 丢事件，因此 FPS、1% low 等仍受采样完整性与口径影响，不保证等同于游戏内或 RTSS 的基准。

真实屏幕切换测试验证了本机主屏；多显示器热插拔、全部显示器型号、休眠恢复以及三种游戏渠道的实际完整流程未覆盖。当前系统下驱动接受 2880×2160@240Hz，不表示其他机器一定支持。

公开测试源码和匿名化 fixture 位于 tests/；进程名、PID 与交换链标识已替换，保留帧间隔供回归测试。其显示后端与正式版接口相同，隔离测试可注入模拟接口。真实显示测试调用正式分辨率模块，并有独立恢复保护。

功能与本机测试结论可信度：高；长期 CPU、游戏性能收益与其他硬件兼容性：尚未确认。

## AeroPanel 发布复核

发布时重新编译改名后的源码并执行同一套 62 项测试，结果见 test-results.txt。上述资源采样与真实显示切换是改名前合并版的数据，不是重新测量的 AeroPanel 长期游戏基准。

改名后的发行 EXE 在空目录完成 30 秒运行检查，退出码 0；托盘添加、删除与恢复检查通过，三种图表样式的九项渲染检查通过。本次桌面场景接收 1677 个有效帧间隔，读取 20 个传感器；结束时主进程驻留内存 13.51 MiB、私有提交 3.16 MiB。此为短时运行检查，未测游戏性能收益，也不包含采集子进程及 Afterburner 的内存。

## v3.0.1 银狼外观开销

2026-11-19，在独立新配置目录中分别进行约 10 秒主进程采样，16 个逻辑处理器，FPS 采集与分辨率切换均关闭。各轮为独立进程，缓存和运行时状态可能不同。

| 设置状态 | 驻留 MiB | 私有提交 MiB | 整机归一化 CPU |
|---|---:|---:|---:|
| 窗口打开，背景关闭 | 15.320 | 3.301 | 0.08788% |
| 窗口打开，背景开启 | 17.039 | 4.172 | 0.01953% |
| 设置窗口关闭 | 14.188 | 3.254 | 0.00976% |

位图本身 921600 字节（约 0.88 MiB）。资源是预模糊静态图片，不做运行时模糊；仅在重绘时进行 GDI 拉伸绘制。关闭设置会释放位图、内存 DC 和窗口图标，但 Windows 的资源文件映射页与工作集缓存不保证立即回收。短时 CPU 差异不能证明背景使程序更快或完全没有 CPU 开销。

本版 69 项检查全部通过，包括背景开关、有效控件渲染、关闭释放以及十次反复打开关闭不累计 GDI 句柄。此采样不含 PresentMon、Afterburner，不是游戏性能基准。


## 2026-11-19：具体图形 API 识别

新增独立 x64 `ApiProbe`，嵌入主 EXE，启动时逐字节验证后释放到自己的 runtime 目录。它只订阅自己的 ETW 会话，收集设备创建调用栈，不向游戏注入代码，不读取 RTSS 共享内存。通过本机命名管道连接主程序；校验管道客户端 PID，拒绝远程客户端。退出通过独立停止事件和父进程句柄触发，会关闭自己创建的会话。主程序仍可运行于普通权限。

通过本机自制程序完成独立检测和集成管道检测两轮测试：

| 测试程序 | 实际检测结果 | 验证范围 |
|---|---|---|
| x64 D3D9 | D3D9 | 设备创建及短时渲染 |
| x64 D3D10 | D3D10 | 设备创建及短时渲染，排除底层 D3D11 包装误判 |
| x64 D3D11 | D3D11 | 设备创建及短时渲染 |
| x86 D3D11 | D3D11 | 32位进程实际调用栈 |
| x64 D3D12 | D3D12 | 设备创建；未在此测试中验证完整 D3D12 帧呈现 |
| x64 OpenGL | OpenGL | 上下文创建及短时渲染 |
| x64 Vulkan | Vulkan | 实例/设备创建；未在此测试中验证 Vulkan swapchain 帧呈现 |

84项现有/新增回归检查通过，含进程创建时间校验以防 PID 重用、共享驱动 DLL 不推断 API、D3D10 包装路径、内嵌检测器释放以及停止事件清理。

限制：检测依赖收到设备创建调用栈，建议先启动 AeroPanel，再启动游戏。已经运行的游戏、权限不足或调用栈缺失时保留 PresentMon 的 D3D9/DXGI/通用 FPS 标签。进程中观察到多个 API 时显示组合标签，不声称其中某一个必然对应每一帧。模块是否加载本身不构成 API 判断依据。

《三角洲行动》实际权限对照：普通权限模块快照返回错误5；管理员权限快照成功。设置已加入可持久保存的增强 API 识别选项（Capture/APIAdmin），仅检测模块通过 UAC 提权；主界面不强制管理员运行。管理员设置不会关闭 UAC。游戏内实际标签仍需重新启动游戏后核对，不能用启动器的 D3D11/D3D12 结果代替。

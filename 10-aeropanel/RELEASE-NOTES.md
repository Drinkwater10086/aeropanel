# AeroPanel v3.0.13

- 新增 Start-AeroPanel.ps1 启动器。启动时检查 GitHub 最新正式版，优先通过 GitProxy 下载，并按 GitHub 提供的 SHA-256 验证，可回退到 GitHub 直连。
- 更新保留旧版并迁移设置及分辨率规则。直接启动 AeroPanel.exe 可跳过更新检查。
- 新增 Check-Environment.ps1，检查 PresentMon 所需权限及 PawnIO 驱动状态，提供官方驱动安装流程。

## 验证

本机测试了 v3.0.11 到 v3.0.12 的真实下载、校验和配置迁移，拦截启动调用以保留正在运行的实例。113 项自动回归测试通过。

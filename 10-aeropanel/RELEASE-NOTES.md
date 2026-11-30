# AeroPanel v3.0.16

- 点击「检查依赖」时，如果系统未注册 PawnIO，自动下载官方 PawnIO 2.2.0 安装包。
- 优先使用 GitProxy 加速，下载或校验失败时回退到 GitHub 直连。
- 校验安装包 SHA-256 和 Authenticode 签名。经用户确认后打开驱动安装向导。
- 模拟驱动缺失时已实测 GitProxy 下载及验签，未执行驱动安装。115 项 Windows 回归测试通过。

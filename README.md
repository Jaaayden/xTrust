<div align="center">

<img src="resource/icon.png" alt="xTrust Logo" width="96" />

# xTrust

面向深信服 **aTrust** 的跨平台开源 VPN 客户端（同时兼容 **EasyConnect**）

基于 Qt 6 与 [`xtrust-core`](https://github.com/Jaaayden/xtrust-core)（源自 `zju-connect`）核心构建，支持多配置并发、Web SSO 静默登录与零流量代理测活。

[![Build](https://github.com/Jaaayden/xTrust/actions/workflows/build.yml/badge.svg)](https://github.com/Jaaayden/xTrust/actions/workflows/build.yml)
[![Release](https://img.shields.io/github/v/release/Jaaayden/xTrust)](https://github.com/Jaaayden/xTrust/releases)
[![Downloads](https://img.shields.io/github/downloads/Jaaayden/xTrust/total)](https://github.com/Jaaayden/xTrust/releases)
[![License](https://img.shields.io/github/license/Jaaayden/xTrust)](LICENSE)

[功能特性](#功能特性) · [安装与下载](#安装与下载) · [快速开始](#快速开始) · [代理分流与测活](#代理分流与测活) · [从源码构建](#从源码构建) · [架构与开发](#架构与开发)

</div>

<br />

<div align="center">
<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/main-dark.png" />
  <source media="(prefers-color-scheme: light)" srcset="docs/main.png" />
  <img src="docs/main.png" alt="xTrust 主界面" width="840" />
</picture>
</div>

<details>
<summary>查看配置设置界面截图（网络与代理）</summary>
<br />
<div align="center">
<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/proxy_setting-dark.png" />
  <source media="(prefers-color-scheme: light)" srcset="docs/proxy_setting.png" />
  <img src="docs/proxy_setting.png" alt="xTrust 配置设置 — 网络与代理" width="560" />
</picture>
</div>
</details>

---

## 功能特性

- **双协议与多种认证方式**：支持 **aTrust** 与 **EasyConnect** 协议；内置服务端认证探测，支持账号密码、短信验证码、图形验证码、TOTP（支持填写 Base32 密钥自动生成）、RADIUS 动态口令、EasyConnect 客户端证书（`.p12` / `.pfx`）及授信设备管理。
- **Web SSO 自动与静默登录**：支持 CAS / OAuth2 单点登录，各配置 Cookie 独立持久化；可记住凭据自动填充，并支持后台静默认证（仅在需要图形验证码等人工交互时自动弹出窗口）。
- **多配置并发与端口防冲突**：支持同时连接多个 VPN 配置，新建配置时自动分配不冲突的本地端口；启动前自动检查本地端口冲突与 TUN 互斥约束；支持按配置筛选运行日志、一键复制本地代理地址。
- **完善的网络与代理能力**：提供本地 SOCKS5 / HTTP 代理、局域网共享（绑定 `[::]`）、系统代理与 Proxy Bypass、内置 `http://xtrust.health.invalid/` 零流量虚拟测活域名、定时保活、多线路自动优选、Shadowsocks / 直连前置代理、本地 DNS 监听、TCP/UDP 端口转发及 TUN 虚拟网卡模式（支持系统路由、DNS 劫持与 aTrust Fake IP）。
- **轻量原生体验**：自动适配系统浅色 / 深色主题；macOS 使用系统原生 `WKWebView`、Windows 使用系统原生 Edge `WebView2` 替代 QtWebEngine（安装包均约 20 MB），macOS 还支持一体化透明标题栏、顶部菜单栏图标与 Dock 图标独立开关；Windows / Linux 支持系统托盘后台驻留。
- **配置迁移、备份与自动更新**：首次启动自动无损迁移旧版 **EZ4Connect** 配置；支持单配置 `.ini` 与多配置 `.json` 合集导入导出（支持关闭「导出时包含密码与密钥」以脱敏导出）；内置应用内更新检查、下载与 `SHA256SUMS.txt` 校验安装。

## 安装与下载

前往 [GitHub Releases](https://github.com/Jaaayden/xTrust/releases) 下载对应平台的最新版本（每次发布均附带 `SHA256SUMS.txt` 校验文件）：

| 平台 | 架构 | 安装包 | 安装方式 |
| --- | --- | --- | --- |
| **macOS** | `arm64` / `x64` | `xTrust-vX.X.X-macos-ARCH.dmg` | 打开 DMG 并将 `xTrust.app` 拖入「应用程序」目录 |
| **Windows** | `x64` / `arm64` | `xTrust-vX.X.X-windows-ARCH.zip` | 解压至同一目录后双击运行 `xTrust.exe` |
| **Linux** | `x64` / `arm64` | `xTrust-vX.X.X-linux-ARCH.AppImage` | 赋予执行权限后运行（`chmod +x xTrust-*.AppImage`） |

### 平台注意事项

- **macOS**：当前 GitHub Actions 发布包使用 ad-hoc 签名（未经过 Apple 公证）。首次打开如遇“无法验证开发者”或“应用已损坏”提示，可在「系统设置 → 隐私与安全性」中点击允许，或在终端执行：
  ```bash
  xattr -dr com.apple.quarantine /Applications/xTrust.app
  ```
- **Windows**：如遇缺少 DLL 报错，请先安装 Microsoft Visual C++ 可再发行程序包（[x64](https://aka.ms/vs/17/release/vc_redist.x64.exe) | [arm64](https://aka.ms/vs/17/release/vc_redist.arm64.exe)）；启用 TUN 模式需要管理员权限（安装包已内置 Wintun 驱动）。
- **Linux**：
  - `x64` AppImage 需 `glibc >= 2.31`（Ubuntu 22.04 及以上版本可正常运行，受限于 GitHub Actions Runner）；
  - `arm64` AppImage 需 `glibc >= 2.38`（Ubuntu 24.04 及以上版本可正常运行，受限于 [Qt 6 官方支持平台](https://doc.qt.io/qt-6/supported-platforms.html)）；
  - 如当前系统不满足依赖要求，请参考下方 [从源码构建](#从源码构建) 自行编译运行。

## 快速开始

1. **创建并配置 VPN**：首次启动会自动打开配置引导；之后可在主界面点击 **+ 新建配置**，通过 **配置引导** 或 **设置** 填写服务器地址、协议、认证方式与凭据（也可在 **应用设置** 中导入已有 `.ini` / `.json` 备份）。
2. **连接服务器**：在左侧配置卡片中切换开关即可连接；多配置场景下可同时保持多个非冲突连接，并随时通过主界面、顶部菜单栏或系统托盘单独切换或点击 **全部断开**。
3. **接管或分流流量**：
   - **系统代理模式**：连接后点击右侧详情区 **设为系统代理**，或在「配置设置 → 连接」中开启 **自动设置系统代理**，并可按需设置 **系统代理排除地址**（使用半角分号 `;` 分隔）。
   - **代理工具分流模式**：点击右侧详情区的 `SOCKS5` / `HTTP` 标签即可一键复制本地地址（默认 `127.0.0.1:11080` / `127.0.0.1:11081`），填入 Surge / Clash / Mihomo。

### 命令行参数

| 参数 | 说明 |
| --- | --- |
| `--config-path <path>` | 使用指定的配置文件路径启动（单配置覆盖模式） |
| `--connect` | 启动后立即连接当前选中的配置 |

## 代理分流与测活

xTrust 在各配置的 SOCKS5 监听端口上拦截对 `http://xtrust.health.invalid/` 的探活请求——当 VPN 会话正常时在本地直接响应 `HTTP 204 No Content`，异常或未连接时拒绝连接，从而实现**零隧道流量**的健康检查。

以下为 Surge 的最小配置示例：

```ini
[Proxy]
xTrust = socks5, 127.0.0.1, 11080, test-url=http://xtrust.health.invalid/
```

> [!NOTE]
> 开启「定时保活」时，保活 URL 应填写内网轻量可达地址，**请勿**填写 `xtrust.health.invalid`。

如果需要配合 Clash / Mihomo 进行规则分流或使用 TUN 防回环配置，请参阅：[高级使用方式](docs/ADVANCED_USAGE.md)。

## 从源码构建

### 构建依赖

- CMake >= 3.12 与支持 C++17 的编译器
- Qt 6 >= 6.5（CI 使用 `6.10.3`）：需包含 `Core`、`Concurrent`、`Gui`、`Widgets`、`Network`；Linux 还需 `WebEngineWidgets`、`WebChannel`（macOS 直接链接原生 `WebKit`、`Cocoa` 与 `UserNotifications` 框架；Windows 使用 Microsoft Edge WebView2 SDK，构建时自动从 NuGet 获取）
- 运行时核心：[`xtrust-core`](https://github.com/Jaaayden/xtrust-core) 可执行文件，放置在 `xTrust` 同级目录（macOS 为 `xTrust.app/Contents/MacOS/`）或系统 `PATH` 中；各平台打包脚本位于 [`scripts/`](scripts/)。

### 编译与测试

```bash
cmake -DBUILD_TESTING=ON -DCMAKE_BUILD_TYPE=Release -S . -B build
cmake --build build --config Release --parallel
ctest --test-dir build --build-config Release --output-on-failure
```

## 架构与开发

xTrust 采用轻量级分层架构，按职责划分为四个主要层级，并配有覆盖核心逻辑与界面流程的单元测试：

- `core/`：连接领域模型、冲突检测与会话状态机，不依赖界面与平台实现
- `application/`：连接会话管理、多配置调度、系统代理会话与配置迁移等应用服务
- `infrastructure/`：`QProcess`、`QSettings`、平台集成、日志与更新校验等实现
- `presentation/`：Qt Widgets 主界面、设置弹窗及各 Coordinator
- `tests/`：基于 CTest 的单元测试与界面无头测试

详细分层与依赖规则请参阅：[架构说明](docs/ARCHITECTURE.md)。

## 路线图

如有功能建议或问题反馈，欢迎在 [GitHub Issues](https://github.com/Jaaayden/xTrust/issues) 中提出！

- [x] 支持 Windows / macOS / Linux 跨平台构建与发布
- [x] 支持多 VPN 配置并发连接与独立端口管理
- [x] 支持手动设置系统代理排除地址（Proxy Bypass）
- [x] 支持应用内自动更新与 SHA256 校验
- [ ] 使用系统密钥链安全存储密码与密钥
- [ ] 支持 Apple 官方签名公证与包管理器分发（如 Homebrew / AUR）

## 许可证

本项目遵循 [GNU General Public License v3.0](LICENSE) 开源。

## 致谢

- [chenx-dust/EZ4Connect](https://github.com/chenx-dust/EZ4Connect)
- [Mythologyli/zju-connect](https://github.com/Mythologyli/zju-connect)
- [Mythologyli/ZJU-Connect-for-Windows](https://github.com/Mythologyli/ZJU-Connect-for-Windows)
- [lyc8503/EasierConnect](https://github.com/lyc8503/EasierConnect)

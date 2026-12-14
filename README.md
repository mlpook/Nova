# Nova

> Nova 是基于 [Lume Desktop](https://github.com/HloongDev/Lumedesktop) 的修改版 Windows 桌面美化客户端。
> 原项目版权归 Lume 作者所有；本仓库按其 AGPL-3.0 条款继续分发，并使用自己的名称与图标。

> **关于本分支**
>
> 本仓库是 [HloongDev/Lumedesktop](https://github.com/HloongDev/Lumedesktop) 的修改版，
> 在原始客户端基础上把 [Windhawk](https://windhawk.net) 模块引擎**完整内嵌**进来，
> 变成一个自带模块商店、模块管理、安装进度和内核自愈能力的单体桌面美化应用。
>
> 主要改造（详见 [`docs/WINDHAWK-INTEGRATION.md`](docs/WINDHAWK-INTEGRATION.md)）：
>
> - 内嵌 Windhawk 内核：模块从下载、编译、注入到卸载全流程在应用内完成，不再需要单独安装官方 Windhawk。
> - 模块商店：接入 Windhawk 官方模块仓库，支持搜索、筛选、分页加载、已安装标记与一键更新。
> - 安装进度：真实下载百分比 + 编译阶段状态，行内进度条，不占布局、不抖动。
> - 内核数据便携化：模块数据与编译产物全部落在程序目录内，整包可迁移。
> - 内核守护：服务状态实时检测、异常告警条、崩溃自动重启与开机守护。
>
> 依 AGPL-3.0 第 7 条的商标条款，**分发本修改版请使用你自己的名称和图标**，
> 不要沿用 “Lume” 的名称、标志与图标。

这是 Nova（基于 Lume Desktop）的 Windows 桌面客户端源码，包含壁纸、桌面组件、任务栏、Dock、灵动岛、音乐等模块。
本次导出的版本和源码提交写在 [`SOURCE-REVISION.txt`](SOURCE-REVISION.txt)。
源码同步与安装包发布分别进行；同版本号也可能包含后续修复，请用源码提交号区分快照。

> **关于发布包**：上游原版（Lume Desktop）的安装包与版本说明在
> [HloongDev/Lumedesktop releases](https://github.com/HloongDev/Lumedesktop/releases)，
> 那是**另一个产品**。Nova 自己的构建产物请从本仓库的 Releases 页面获取，两者不要混用。

## 功能

- 静态与动态壁纸、桌面组件和个性化材质。
- Dock、启动台和 Windows 任务栏美化。
- 灵动岛、日历、待办、倒数日与桌面时钟。
- 音乐播放、歌词可视化及在线音乐平台适配。

## 在线资源与更新

- **更新**：本fork 的「检查更新」只读取本仓库的 GitHub Releases（[`mlpook/Nova`](https://github.com/mlpook/Nova)），
  不访问上游项目的更新服务。发布安装包时，请在 Release 里附带名为 `NovaSetup-<版本号>.exe` 的文件，
  并在 Release 说明中写一行 `sha256:<64 位十六进制校验和>`；缺少校验和的 Release 会被客户端拒绝，
  这是故意的——安装包的完整性校验不会被跳过。
  便携版以 `NovaPortable-<版本号>.zip` 发布在 Releases 中，解压后直接运行 `Nova.exe`；同样建议在说明里附 `sha256:` 校验和。
  自动更新只应用于 `NovaSetup-*.exe` 安装包，便携版需要手动下载替换。
- **壁纸与音乐等在线内容**：官方壁纸目录、壁纸图片 CDN，以及网易云音乐 / QQ 音乐 / 酷狗等平台的
  封面、歌词与音源，仍沿用上游项目的公开服务地址（`static.lumedesktop.com`、腾讯云 COS 及相应音乐平台接口）。
  这些是运行时依赖的第三方资源，Nova 本身不托管也不修改它们；若相关服务不可用，对应的在线内容会失效，
  本地壁纸与已下载资源不受影响。相关域名在客户端 CSP 与白名单中均有明确登记。
- **账号与天气**：账号体系继续使用上游的 `account/auth/static.lumedesktop.com` 服务；天气数据来自
  Met Norway 开放接口。这些功能依赖外部服务的可用性。

## 目录

| 入口 | 内容 |
|---|---|
| [`native-rebuild/`](native-rebuild/) | 客户端源码、资源、测试与构建脚本 |
| [`BUILDING.md`](BUILDING.md) | 编译、测试和安装包生成方法 |
| [`THIRD-PARTY.md`](THIRD-PARTY.md) | 第三方组件与许可 |
| [`SOURCE-REVISION.txt`](SOURCE-REVISION.txt) | 本次源码快照版本与来源 |

## 软件展示

![Nova 桌面组件、启动台与 Dock 界面](showcase/lume-desktop-software-overview.png)

![Nova Dock 交互演示](showcase/lume-desktop-dock-motion.gif)

![Nova 桌面界面交互演示](showcase/lume-desktop-wide-motion.gif)

## 许可

Copyright (C) 2026 Lume 作者（原始项目）
Copyright (C) 2026 Nova 修改版作者（本仓库新增与修改的部分）

本程序（包括 Lume 作者自己编写的全部代码）按 **GNU Affero General Public License 第 3 版（AGPL-3.0）**
发布，全文见 [`LICENSE`](LICENSE)。第三方组件保留其原有许可，见下文。

你可以按 AGPL-3.0 的条款使用、研究、修改和再分发本程序。本程序不提供任何担保。
AGPL-3.0 第 7 条允许保留商标条款：本授权不包括使用 “Lume” 名称、标志和图标的权利。
分发修改版时，请使用你自己的名称和图标。

程序中包含的第三方组件按各自的许可使用，清单和对应义务见 [`THIRD-PARTY.md`](THIRD-PARTY.md)，
许可原文随代码放在对应目录里（`licenses/`、`*/licenses/`、`*NOTICE*`、`*SOURCES*`）。主要包括：

- Folia Major（AGPL-3.0）：音乐界面的可视化、歌词特效、背景与材质，以及在线音乐协议。
- Mineradio（GPL-3.0）：星河粒子特效（经 Folia 移植）。
- TranslucentTB 2026.1（GPL-3.0）：Windows 11 任务栏核心，源码与 Lume 补丁见
  `native-rebuild/vendor/taskbar-runtime/2026.1/`。
- 以及 Three.js、PixiJS、React、Tiptap、KaTeX、lunar-javascript、OpenCC、nlohmann/json 等宽松许可的库。

不在本仓库里的部分：

- **服务端**（账号、壁纸目录与下载、更新信息）不随客户端分发，不在本源码范围内。客户端连接这些
  服务的地址写在源码里，你可以改成自己的服务。
- **壁纸播放器 mpv**：安装包里的 `wallpaper-runtime/mpv.exe` 是第三方预编译程序（独立进程运行），
  见 `THIRD-PARTY.md` 的 mpv 一节；Lume 自己写的 mpv 插件 `lume-mpv-stream.dll` 的源码在
  `native-rebuild/platform/windows/wallpaper/lume_mpv_stream.cpp`。

## 免责声明

- 本仓库源代码仅供学习、研究与技术交流使用。
- 在线音乐功能仅在用户以**本人的第三方音乐平台账号**登录后，于该账号已有的权限范围内播放内容、读取歌单与歌词，
  仅供个人学习、欣赏使用，不涉及任何商业用途，Lume 亦不以该功能谋取商业利益。
  本项目与相关平台不存在任何合作、授权或从属关系，相关名称与商标归其各自所有者所有。
- 本项目**不提供、也不接受**任何破解、解锁会员、绕过付费、下载或导出受保护内容的功能或代码贡献。
  歌曲、歌词、封面等内容的著作权归其权利人所有。
- 使用第三方服务须遵守该平台的用户协议。因使用本项目导致的账号限制、封禁或其他后果，由使用者自行承担。
- 请勿将本项目用于任何违反法律法规或侵害他人合法权益的用途。基于本项目的修改版本及其使用，由修改者和使用者自行负责。
- 如权利人认为本项目的内容侵犯了其合法权益，请通过 GitHub Issues 联系，我们会在核实后及时处理。
- 本程序按“现状”提供，不提供任何明示或默示的担保，详见 `LICENSE` 第 15、16 条。

## 构建

见 [`BUILDING.md`](BUILDING.md)。

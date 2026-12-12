# Windhawk 内核集成说明

本文档说明本分支如何把 [Windhawk](https://windhawk.net) 的模块引擎内嵌进 Lume，
使它成为一个不依赖官方安装的单体应用。面向想继续改造这份代码的人。

---

## 1. 为什么要这么做

Windhawk 是 Windows 的「模块化系统改造」框架：每个 mod 是一段 C++ 源码，
本地编译成 DLL 后由常驻**注入服务**塞进目标进程（explorer、dwm、各种应用），
在目标进程里 hook 函数实现改造。

Lume 本身是桌面美化应用（壁纸、任务栏、Dock、灵动岛等），和 Windhawk 的
「改任务栏 / 改资源管理器 / 改窗口动画」正好是同一批用户场景。原来的做法是让用户
分别装两个程序，两个托盘图标，两套更新。本分支把它们合成一个。

关键点：**Windhawk 的注入能力全部来自那个常驻服务**。服务停掉，所有模块立刻失效，
而界面看起来毫无异常 —— 这是最容易误判为「模块没移植过来」的地方。所以集成不只是
「调个命令行」，还要把服务生命周期一起管起来。

---

## 2. 架构

```
┌─────────────────────────────────────────────────────────┐
│ Nova.exe (C++ / Win32)                                  │
│   ├─ WebView2  ──>  ui/  (原生 ES modules, 无打包)       │
│   └─ applicationHandler  <── postMessage 命令 (JSON)     │
│         │                                                │
│         ├─ windhawk_cli.cpp   调用 windhawk-cli.exe      │
│         ├─ HttpGetToFile()    WinHTTP 下载 .wh.cpp       │
│         └─ 服务工作线程 ──> PostThreadMessageW 回传 UI    │
└─────────────────────────────────────────────────────────┘
                          │
                          ▼
┌─────────────────────────────────────────────────────────┐
│ Windhawk 内核（跟随程序目录分发，不装官方版）              │
│   windhawk.exe -service   ← SYSTEM 服务，注入器           │
│   Engine/2.0.0/64/windhawk.dll  ← 被注入到目标进程        │
│   Engine/2.0.0/Compiler/       ← 模块编译工具链           │
│   windhawk-cli.exe             ← 命令行接口              │
│   windhawk-mod.exe             ← mod 工具进程             │
└─────────────────────────────────────────────────────────┘
```

### 消息通道

页面用 `webview.postMessage()` 发一条 JSON 命令：

```json
{ "scope": "windhawk", "action": "install", "id": "invisible-borders", "payload": {} }
```

C++ 侧 `desktop_application.cpp` 的 `applicationHandler` 收下后进工作线程执行，
结果通过 `PostWindhawkJson(kind, status, id, payload)` 推回页面。
UI 线程在 `DrainPendingWork()` 里消费队列 —— 工作线程不能直接碰 WebView2。

动作白名单在 `ui/bridge.js` 的 `WH_ACTIONS`，回传类型在 `WH_KINDS`，
**两边必须同步加**，否则消息会被静默丢弃。

当前动作：`list` `repo` `detail` `show` `install` `update` `remove` `enable` `disable`
`versions` `source` `settings` `saveSettings` `mcp` `serviceState`。

---

## 3. 改了哪些文件

| 文件 | 作用 |
|---|---|
| `native-rebuild/platform/windows/windhawk_cli.{h,cpp}` | 封装 `windhawk-cli.exe` 调用；`HttpGetToFile()` 负责下载模块源码（WinHTTP，跟随 302，带进度回调） |
| `native-rebuild/apps/shell/desktop_application.cpp` | `windhawk` 作用域的命令分发、安装/更新线程、服务状态查询、下载缓存目录 |
| `native-rebuild/ui/windhawk.js` | 模块商店 / 列表 / 详情 / 设置的纯函数渲染（`windhawkStore()` 返回 HTML 字符串） |
| `native-rebuild/ui/app.js` | 安装状态机、进度消息处理、滚动位置保持、筛选与搜索 |
| `native-rebuild/ui/bridge.js` | 动作与消息类型白名单 |
| `native-rebuild/ui/app.css` | `.WhStoreRow` `.WhProg` `.WhWarn` 等样式 |

UI 目录会被 `cmake/StageUi.cmake` 全量 GLOB 进 `ui_integrity_manifest.h`，
所以**任何 ui 改动都必须重新编译**，否则运行时完整性校验会拒绝加载。

---

## 4. 数据目录与便携化

内核有**两套独立的配置**，这是最容易踩的坑：
根 `windhawk.ini` 只管 UI / CLI，注入引擎读的是 `Engine/<版本>/engine.ini`。
改一个不会带动另一个。

```
<程序目录>/
├─ windhawk.ini                 # App 侧：Portable=0, AppDataPath=Data
├─ Engine/2.0.0/
│   ├─ engine.ini               # 引擎侧：AppDataPath=..\..\Data\Engine
│   ├─ Compiler/                # 模块编译工具链
│   └─ {32,64,arm64}/windhawk.dll
└─ Data/
    ├─ settings.ini             # App 设置（含 HideTrayIcon）
    ├─ ModsSource/              # 模块源码
    └─ Engine/
        ├─ Mods/{32,64,arm64}/  # 编译产物 DLL
        ├─ ModsWritable/
        └─ Symbols/             # 调试符号缓存
```

### 两个必须记住的细节

1. **`engine.ini` 的 `AppDataPath` 要写相对 `engine.ini` 自身目录的路径**
   （即 `..\..\Data\Engine`）。写 `Data\Engine` 会失败 —— 注入进程的执行目录是
   `system32`，相对路径会被解析到错误位置。

2. **引擎侧保持 `Portable=0` + 注册表键**。模块的启用状态和每个模块的个性化设置
   存在 `HKLM\SOFTWARE\NovaEngine\Engine\Mods` 里，改成 `Portable=1` 会全部丢失。
   便携性靠 `AppDataPath` 保证就够了，两者不冲突。

3. **App 侧的 `windhawk.ini` 也必须是 `Portable=0`**（`AppDataPath=Data` 照旧用相对
   路径）。写成 `Portable=1` 时，CLI 改从 ini 里找模块记录，`mod show` /
   `mod config get` / `mod settings get` / `mod localize` 全部报
   `Mod not installed`（退出码 4）—— 表现就是详情页一直转圈、设置项和注入范围空白，
   而 `mod list` 却正常。这个组合曾被误当成「CLI 缺陷」，真正的原因是 `Portable=1`。

4. **`Portable=0` 时应用设置存在注册表里，`Data/settings.ini` 不参与读取。**
   托盘隐藏开关因此要两边都写：`HKLM\SOFTWARE\NovaEngine\Settings` 的
   `HideTrayIcon=1`（DWORD）+ `Data/settings.ini` 的同名项。只写 ini 会看到托盘
   又冒出两个图标。`portable-setup.ps1` 已经两处都处理。

`engine.ini` 是 **UTF-16 LE + BOM + CRLF**；根 `windhawk.ini` 是 **UTF-8（无 BOM）**。
写错编码内核读不到，会退回到默认的 `%ProgramData%` 路径。改之前先看原文件的
前两个字节，按原编码写回。

### 详情页读不到记录时

CLI 的 `mod show` 会失败的两种情形：模块记录在注册表里缺失（源码还在、DLL 没了），
或者保存的设置值过不了模块自己的 schema 校验（例如老版本存的
`instance[0].radius` 类型不兼容）。后端在 `mod show` 返回空时会退到
`mod list` + `repo show` 组装一份概要，并打上 `degraded:true`；前端据此显示
「只能读到概要信息」的提示条，隐藏保存按钮，而不是永远停在「正在读取模块信息…」。
两条路都拿不到时才回 `unavailable`，界面给出错误文本和「重试」按钮。

---

## 5. 安装一个模块的完整流程

1. UI 点「安装」→ `{action:"install", id}`。
2. C++ 从 `https://cdn.jsdelivr.net/gh/ramensoftware/windhawk-mods@main/mods/<id>.wh.cpp`
   下载源码到 `<程序目录>/cache/mods/<id>.wh.cpp`，边下边回推百分比。
3. 调 `windhawk-cli mod install --file <本地路径> --yes` 编译并安装。
4. 回推 `phase:"compile"`（编译耗时不可预测，界面走不确定态动画）。
5. 完成后回推 `{kind:"installed"}`，UI 刷新已安装列表。

**不要用 `mod install <id>`。** CLI 2.0.0-beta.1 会把它拼成 `external@<id>`，
被自己的 `getModConfig` 校验器拒绝（只允许 `[0-9a-z-]`）。必须走 `--file`。

**成功标志是输出里含 `Installed from file`**，不是退出码 —— 编译失败时 CLI 也返回 0。

`--file` 安装的模块 id 是 `local@<原 id>`，和仓库里的 `<id>` 是两条记录。
UI 侧统一用 `whBaseId()` 去掉前缀再做匹配，否则「已安装」标记和更新按钮全都会失效。

---

## 6. 服务生命周期

注入引擎是 SYSTEM 服务，路径形如 `"<程序目录>\engine\windhawk.exe" -service`。

**服务和 Nova 主程序同生共死。** 主程序启动时 `StartService`，退出时
`ControlService(STOP)` 并等它彻底停掉；服务一停，注入到各进程里的模块会全部卸载、
引擎自己的托盘与辅助进程一起退出。服务的启动类型是**手动（Start=3）**，开机不会
自己跑起来 —— 这样「关掉软件 = 模块全停」才成立。

**SCM 里的服务名必须留 `Windhawk`。** `windhawk.exe` 的 `service.cpp` 是按这个名字
反查自己的，tray / UI 进程用它判断服务在不在。曾经把它改名成 `NovaEngine`，结果
每次启动服务都会弹一个 `Windhawk error: 指定的服务未安装`（`0x80070424`）的模态框。
对外露出的显示名才改成 `Nova Engine`（`DisplayName`），SCM 键名保持 `Windhawk`。

**主程序不要提权。** 起停服务看着像管理员动作，但 Windows 给服务的默认 DACL 本来就
允许交互用户 `SERVICE_START` / `SERVICE_STOP`，非提权进程实测可以正常起停；而一旦
给 exe 加上 `requireAdministrator`，WebView2 的浏览器进程在高完整性级别下起不来，
页面会一路走到 `navigation-failed`（加 `--no-sandbox` 也没用）。所以主程序保持
`asInvoker`，`portable-setup.ps1` 里也不要给 exe 加提权清单。

- **应用内**：每次进入模块页面查一次 `serviceState`，服务没跑就在顶部显示橙色告警条，
  明确告诉用户「模块现在全部不生效」。
- **系统层**：服务配了崩溃自动重启（1s / 5s / 10s，失败计数 1 天重置）。

配置服务路径时注意：`sc.exe config` 和 `Set-CimInstance` 都会把路径两侧的引号吞掉，
路径含空格时服务就起不来。可靠做法是直接写注册表
`HKLM\SYSTEM\CurrentControlSet\Services\Windhawk` 的 `ImagePath`。

**不要注入 Nova 自己。** 引擎默认会向每个新进程注入 `windhawk.dll`，模块的设计前提是
跑在目标程序里；一旦注入 shell 进程，会在启动阶段直接访问空指针，日志一行都留不下。
排除分两层：

1. **引擎全局表 `engine.exclude`**（`HKLM\SOFTWARE\NovaEngine\Engine\Settings\Exclude`）：
   对所有模块生效，包括以后新装的。`EnsureGlobalEngineExclusion()` 在服务启动后经 CLI
   把 `Nova.exe`、旧名 `LumeShell.exe` 和 `msedgewebview2.exe` 补进去 —— 主程序在标准
   UAC 下写不了 HKLM，必须走 SYSTEM 服务这条路；WebView2 也要排除，否则 `Include=*`
   的模块仍可能注入浏览器进程。这条是真正兜底的那层。
2. **逐模块 `ExcludeCustom`**：`EnsureShellExcludedFromInjection()` 在服务启动前尝试把
   `Nova.exe` / `LumeShell.exe` 追加进每个模块的管道分隔排除表，返回值是**本轮真正改动
   的模块数**。所以日志 `injection excluded for 0 mods` 有两种含义，要分开看：
   - 主程序以提权身份运行（本机 UAC 关闭，实测 `elevated:true`、完整性 12288），能写
     HKLM，此时 0 表示 99 个模块的 `ExcludeCustom` 早已含这两个名字，本轮没新增 ——
     **排除是生效的，属正常**。
   - 主程序在标准 UAC 机器上以 asInvoker 中完整性运行，`HKLM\...\Mods` 只给
     Administrators/SYSTEM 写权限，`IsWritable()` 直接 false、函数在枚举前就返回 0 ——
     此时 0 表示**一个字都没写进去**，新装的模块不会自动补排除。
   第二种才是隐患，用下面的全局表兜底（它对两种身份都成立）。

`ModsRegistryPath()` 从 `engine\windhawk.ini` 的 `[Storage] RegistryKey` 读取注册表根
（值形如 `HKLM\SOFTWARE\NovaEngine`，前缀会被剥掉），读不到才退回
`SOFTWARE\NovaEngine\Engine\Mods`。旧实现误读主程序目录下的 `windhawk.ini`（实际不存在），
且没剥 `HKLM\`，等于永远走默认值。

**关窗口要清工具进程。** `-tool-mod` 拉起的 `windhawk.exe` / `windhawk-mod.exe` 是独立
长驻进程，不属于 Windows 服务；只停服务它们会继续活着。`StopEngineProcesses()` 在
启动前和停服后各扫一次，只结束 `<程序目录>\engine\` 下**属于本引擎**的两类进程：
`windhawk-mod.exe`，以及命令行带 `-tool-mod` 的 `windhawk.exe`（命令行用
`NtQueryInformationProcess(ProcessCommandLineInformation)` 读，注意该信息类要求
`ProcessInformationLength` 传缓冲区字节数而非结构体大小）。

不误杀：
- 服务宿主 `windhawk.exe -service` 交给 SCM 优雅停止（`ControlService(STOP)`），**不**强杀 ——
  服务配了崩溃自动重启，强杀会触发它再拉起一个宿主，反而更糟；
- 用户手动拉起的 UI（无参 `windhawk.exe`、`windhawk-ui.exe`）不动；
- 别的 Windhawk 安装（如 `C:\Program Files\Windhawk`）因路径不在本引擎目录而不碰。

限制（无法完全区分时）：命令行读不到时对 `windhawk.exe` 一律不动（宁可留给下次，
也不误杀 UI），因此极少数受保护进程的 `-tool-mod` 可能残留；服务若对 STOP 卡死、
20 秒内没停，看门狗不会强杀（同上，避免触发自动重启），这条会留在日志里。

**崩溃时要靠看门狗收尾。** 上面那套停服 + 扫进程只在 `RunDesktopApplication`
正常返回时执行；主程序一旦崩溃（实测 `Nova.exe` 在 ntdll 里 `0xC0000005`，崩溃转储
落在 `%LOCALAPPDATA%\CrashDumps`），收尾代码整段跳过，服务会带着 `windhawk.exe` /
`windhawk-mod.exe` 继续在后台跑。所以安装崩溃处理器后立刻 `StartEngineWatchdog()`，用同一个
可执行文件拉起一个分离的看门狗（`Nova.exe --engine-watchdog <pid>`，无窗口），连启动期和
停服期的崩溃也能覆盖。看门狗只做一件
事：`WaitForSingleObject` 父进程句柄，父进程无论正常退出还是崩溃都会 signaled，它随后
`SetWindhawkEngineRunning(false)` + `StopEngineProcesses()` 再退出。复用本 exe，不需要
新二进制或改部署清单；`RunDesktopApplication` 最前面识别这个参数，命中就直接走看门狗
逻辑并返回，不创建单例、不建窗口。

**官方提示窗不属于 Nova。** 内核的「模组任务使用中」窗口只是提供「打开 Windhawk」
按钮，Nova 已有自己的模块页面，所以启动后由后台线程关闭；`explorer-treeitem-tweaker`
的「建议重启 Explorer」弹窗也按 Cancel 处理。工具窗口标题里的 ` - Windhawk` 和错误框
标题由 `tools/windhawk/brand_engine.py` 做定宽替换，服务名、注册表路径、协议字符串
一律不动。

升级 Windhawk 内核后，`windhawk.ini` 和 `engine.ini` 可能被安装器重写回默认值，
`portable-setup.ps1` 就是用来在做完迁移或升级后重新校准这两份配置的。

---

## 7. 托盘图标

Windhawk 自己的托盘图标（那个带红点的图标）通过 `HideTrayIcon=1` 关掉 —— 这是官方
v1.0+ 支持的设置项，进程照常运行，只是不创建图标。因为 `windhawk.ini` 是
`Portable=0`，这个开关实际读的是注册表 `HKLM\SOFTWARE\NovaEngine\Settings`，
所以 `portable-setup.ps1` 两处都写，只写 ini 会看到托盘又冒出两个图标。
托盘只保留 Nova 一个入口。

---

## 8. 许可

Windhawk 本体是 **GPL-3.0**。本仓库内嵌的是官方二进制，`brand_engine.py` 会替换工具窗口、错误框、
模块标题和语言包中的可见品牌字符串；服务名、注册表路径、模块 ID、URL 与协议保持不变。
这些二进制通过命令行调用，不链接其代码。Nova 自身的改动按 AGPL-3.0 发布。

分发时请保留 `licenses/` 下的全部许可原文，并在你的 README 中说明
Windhawk 的来源与版本。

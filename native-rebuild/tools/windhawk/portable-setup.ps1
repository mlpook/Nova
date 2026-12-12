# Nova 便携包自检/装配脚本
# 用途：把整个 Nova 目录拷到任意位置后，运行本脚本即可重新装配服务与配置。
# 用法：右键「使用 PowerShell 运行」，或在管理员 PowerShell 里执行：
#     powershell -ExecutionPolicy Bypass -File portable-setup.ps1

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$exe  = Join-Path $root 'windhawk.exe'

function Ok($m)   { Write-Host "  [OK]   $m" -ForegroundColor Green }
function Warn($m) { Write-Host "  [警告] $m" -ForegroundColor Yellow }
function Bad($m)  { Write-Host "  [错误] $m" -ForegroundColor Red }

Write-Host ""
Write-Host "Nova 便携包装配" -ForegroundColor Cyan
Write-Host "包目录: $root"
Write-Host ""

# ---------- 1. 完整性检查 ----------
Write-Host "[1/4] 检查关键文件"
$required = @(
    'windhawk.exe',
    'windhawk-core.dll',
    'windhawk-cli.exe',
    'Engine\2.0.0\engine.ini',
    'Engine\2.0.0\64\windhawk.dll',
    'Engine\2.0.0\32\windhawk.dll'
)
$missing = @()
foreach ($rel in $required) {
    if (Test-Path -LiteralPath (Join-Path $root $rel)) { Ok $rel } else { Bad "缺少 $rel"; $missing += $rel }
}
foreach ($rel in @('Data','Data\Engine','Data\Engine\Mods','Compiler','ModsRuntime')) {
    if (Test-Path -LiteralPath (Join-Path $root $rel)) { Ok ($rel + '\') } else { Warn ('缺少目录 ' + $rel + '\') ; $missing += $rel }
}
if ($missing.Count -gt 0) {
    Write-Host ""
    Write-Host "包不完整，无法装配。请从原始包补齐下列项后重试：" -ForegroundColor Red
    $missing | ForEach-Object { Write-Host "    $_" -ForegroundColor Red }
    exit 1
}

# ---------- 1.5 可见品牌字符串（可选，需要 Python） ----------
# 只替换工具窗口标题/错误框里的 Windhawk，不碰服务名、注册表路径和协议。
$brandScript = Join-Path $root 'brand_engine.py'
if (Test-Path -LiteralPath $brandScript) {
    $python = Get-Command python -ErrorAction SilentlyContinue
    if ($python) {
        try {
            & $python.Source $brandScript $exe
            $modDir = Join-Path $root 'Data\Engine\Mods\64'
            if (Test-Path -LiteralPath $modDir) {
                Get-ChildItem -LiteralPath $modDir -Filter '*.dll' |
                    ForEach-Object { & $python.Source $brandScript $_.FullName }
            }
            $localeDir = Join-Path $root 'UI\resources\app\extensions\windhawk\webview\locales'
            if (Test-Path -LiteralPath $localeDir) {
                Get-ChildItem -LiteralPath $localeDir -Recurse -Filter 'translation.json' |
                    ForEach-Object { & $python.Source $brandScript $_.FullName }
            }
            Ok '内核、工具弹窗、模块标题与语言包的可见品牌字符串已替换为 Nova'
        }
        catch { Warn "品牌字符串替换失败: $($_.Exception.Message)" }
    }
    else { Warn '未找到 Python，跳过品牌字符串替换（不影响功能）' }
}

# ---------- 2. 修正配置路径（可选，正常情况下已是相对路径） ----------
Write-Host ""
Write-Host "[2/4] 检查配置文件"
$engineIni = Join-Path $root 'Engine\2.0.0\engine.ini'
$engineText = Get-Content -LiteralPath $engineIni -Raw -Encoding Unicode
if ($engineText -match 'AppDataPath\s*=\s*\.\.\\\.\.\\Data\\Engine') {
    Ok 'engine.ini 使用相对路径，可随目录移动'
}
elseif ($engineText -match 'AppDataPath\s*=\s*(.+)') {
    $old = $Matches[1].Trim()
    Warn "engine.ini 当前为绝对/异常路径: $old"
    $fixed = $engineText -replace '(?m)^AppDataPath\s*=.+$', 'AppDataPath=..\..\Data\Engine'
    Copy-Item -LiteralPath $engineIni -Destination "$engineIni.before-fix" -Force
    [System.IO.File]::WriteAllText($engineIni, $fixed, [System.Text.UnicodeEncoding]::new($false, $true))
    Ok '已改写为相对路径 ..\..\Data\Engine（原文件另存为 engine.ini.before-fix）'
}

$rootIni = Join-Path $root 'windhawk.ini'
if (Test-Path -LiteralPath $rootIni) {
    # 按原文件的编码读写，避免把 UTF-16 的 ini 写成 UTF-8 或反过来。
    $rootBytes = [System.IO.File]::ReadAllBytes($rootIni)
    $isUtf16 = ($rootBytes.Length -ge 2 -and $rootBytes[0] -eq 0xFF -and $rootBytes[1] -eq 0xFE)
    $iniEnc = if ($isUtf16) { [System.Text.UnicodeEncoding]::new($false, $true) } else { [System.Text.UTF8Encoding]::new($false) }
    $rootText = $iniEnc.GetString($rootBytes)
    $needFix = $false
    # Portable=1 时 CLI 改从 ini 读模块记录，mod show / settings get / localize 一律
    # 报 Mod not installed，详情页就没有设置值和注入范围。必须保持 Portable=0。
    if ($rootText -match '(?m)^Portable\s*=\s*1\s*$') {
        Warn 'windhawk.ini 是 Portable=1，CLI 会读不到模块记录，正在改回 Portable=0'
        $rootText = $rootText -replace '(?m)^Portable\s*=.+$', 'Portable=0'
        $needFix = $true
    }
    if ($rootText -match '(?m)^AppDataPath\s*=\s*Data\s*$') { Ok 'windhawk.ini 使用相对路径 Data' }
    else {
        Warn 'windhawk.ini 的 AppDataPath 不是相对路径 Data，正在修正'
        $rootText = $rootText -replace '(?m)^AppDataPath\s*=.+$', 'AppDataPath=Data'
        $needFix = $true
    }
    if ($needFix) {
        Copy-Item -LiteralPath $rootIni -Destination "$rootIni.before-fix" -Force
        [System.IO.File]::WriteAllText($rootIni, $rootText, $iniEnc)
        Ok '已修正 windhawk.ini（原文件另存为 windhawk.ini.before-fix）'
    }
}

# 托盘图标：内核自己的托盘图标已经由 Nova 接管，隐藏它避免出现两个图标。
# hideTrayIcon 是官方 v1.0+ 的设置项（进程照常运行，只是不创建图标）。
$settingsIni = Join-Path $root 'Data\settings.ini'
try {
    $settingsText = if (Test-Path -LiteralPath $settingsIni) {
        Get-Content -LiteralPath $settingsIni -Raw -Encoding Unicode
    } else { "`r`n[Settings]`r`n" }
    if ($settingsText -match '(?m)^HideTrayIcon\s*=\s*1\s*$') {
        Ok '已隐藏内核自带托盘图标（托盘只保留 Nova）'
    }
    else {
        if ($settingsText -notmatch '(?m)^\[Settings\]') { $settingsText = "[Settings]`r`n" + $settingsText }
        if ($settingsText -match '(?m)^HideTrayIcon\s*=') {
            $settingsText = $settingsText -replace '(?m)^HideTrayIcon\s*=.*$', 'HideTrayIcon=1'
        }
        else {
            $settingsText = $settingsText.TrimEnd() + "`r`nHideTrayIcon=1`r`n"
        }
        [System.IO.File]::WriteAllText($settingsIni, $settingsText, [System.Text.UnicodeEncoding]::new($false, $true))
        Ok '已写入 HideTrayIcon=1，内核不再创建自己的托盘图标'
    }
}
catch { Warn "写入 hideTrayIcon 失败: $($_.Exception.Message)" }

# Portable=0 时应用设置存在注册表里，Data\settings.ini 那份不参与读取，所以两边都要写，
# 否则内核托盘图标会重新冒出来，托盘又变成两个图标。
try {
    $regRoot = $null
    if ($rootText -match '(?m)^RegistryKey\s*=\s*(.+?)\s*$') {
        $regRoot = $Matches[1] -replace '^HKEY_LOCAL_MACHINE', 'HKLM:'
        if ($regRoot -notmatch '^HKLM:') { $regRoot = $null }
    }
    if ($regRoot) {
        $settingsKey = Join-Path $regRoot 'Settings'
        if (-not (Test-Path -LiteralPath $settingsKey)) { New-Item -Path $settingsKey -Force | Out-Null }
        New-ItemProperty -LiteralPath $settingsKey -Name 'HideTrayIcon' -Value 1 -PropertyType DWord -Force | Out-Null
        Ok "注册表 $settingsKey 的 HideTrayIcon 已设为 1"

        # 全局排除由 SYSTEM 服务写入，普通用户启动 Nova 无需提权；它覆盖以后新装
        # 的模块，避免只有旧模块的 ExcludeCustom 里有 Nova.exe 而导致新模块注入崩溃。
        $engineSettingsKey = Join-Path $regRoot 'Engine\Settings'
        if (-not (Test-Path -LiteralPath $engineSettingsKey)) { New-Item -Path $engineSettingsKey -Force | Out-Null }
        $currentExclude = [string](Get-ItemProperty -LiteralPath $engineSettingsKey -Name 'Exclude' -ErrorAction SilentlyContinue).Exclude
        $parts = @($currentExclude -split ',' | ForEach-Object { $_.Trim() } | Where-Object { $_ })
        $required = @('LumeShell.exe', 'Nova.exe', 'msedgewebview2.exe')
        $missing = @($required | Where-Object { $parts -notcontains $_ })
        if ($missing.Count -gt 0) {
            $backup = Join-Path $root 'Data\engine-settings-before-exclude.reg'
            if (-not (Test-Path -LiteralPath $backup)) {
                $regExportPath = $engineSettingsKey -replace '^HKLM:\\', 'HKLM\'
                & reg.exe export $regExportPath $backup /y 2>$null | Out-Null
            }
            $parts += $missing
            New-ItemProperty -LiteralPath $engineSettingsKey -Name 'Exclude' -Value ($parts -join ', ') -PropertyType String -Force | Out-Null
            Ok ("全局注入排除已加入 {0} -> {1}" -f ($missing -join ', '), $engineSettingsKey)
        }
        else { Ok '全局注入排除已包含 Nova、旧 Shell 与 WebView2 进程' }
    }
}
catch { Warn "写入注册表 HideTrayIcon/全局排除失败: $($_.Exception.Message)" }

# ---------- 3. 注册服务 ----------
Write-Host ""
Write-Host "[3/4] 注册内核注入服务"
# SCM 名字必须留 Windhawk：windhawk.exe 是按这个名字反查自己的，改了名字以后内核
# 自己的托盘进程会不停弹「Windhawk error：指定的服务未安装」。显示名才是 Nova Engine。
$svcName = 'Windhawk'
$oldName = 'NovaEngine'
$old = Get-Service -Name $oldName -ErrorAction SilentlyContinue
if ($old) {
    try {
        if ($old.Status -eq 'Running') { Stop-Service -Name $oldName -Force -ErrorAction Stop }
        Remove-CimInstance -InputObject (Get-CimInstance Win32_Service -Filter "Name='$oldName'") -ErrorAction Stop
        Ok "已移除旧服务名 $oldName"
    }
    catch { Warn "移除旧服务失败: $($_.Exception.Message)" }
}
$svc = Get-Service -Name $svcName -ErrorAction SilentlyContinue
if ($svc -and $svc.Status -eq 'Running') {
    try { Stop-Service -Name $svcName -Force -ErrorAction Stop; Ok '已停止旧服务' } catch { Warn "停止旧服务失败: $($_.Exception.Message)" }
}
$binPath = '"' + $exe + '" -service'
$svcExists = [bool](Get-Service -Name $svcName -ErrorAction SilentlyContinue)
if (-not $svcExists) {
    try {
        New-Service -Name $svcName -BinaryPathName $binPath -StartupType Manual -DisplayName 'Nova Engine' -ErrorAction Stop | Out-Null
        Ok "服务已创建（显示名 Nova Engine）-> $binPath"
    }
    catch { Bad "创建服务失败: $($_.Exception.Message)" }
}
# 无论新建还是已存在，都用注册表 ImagePath 做最终校准：
# sc.exe / CIM 走命令行解析会把路径两侧的引号吞掉，路径含空格时服务就起不来；
# 注册表是数据写入，引号能原样保留。
try {
    $svcKey = "HKLM:\SYSTEM\CurrentControlSet\Services\$svcName"
    if (-not (Test-Path $svcKey)) { throw "服务注册表项不存在: $svcKey" }
    Set-ItemProperty -LiteralPath $svcKey -Name 'ImagePath' -Value $binPath -ErrorAction Stop
    # Start=3 是按需启动：服务和 Nova 主程序同生共死，开机不自己跑。
    $null = New-ItemProperty -LiteralPath $svcKey -Name 'Start' -Value 3 -PropertyType DWord -Force -ErrorAction Stop
    Ok "ImagePath 已校准（手动启动，随 Nova 启停）-> $binPath"
}
catch { Bad "校准 ImagePath 失败: $($_.Exception.Message)" }

# 崩溃自动重启（1s / 5s / 10s，失败计数 1 天后重置）
$null = & sc.exe failure $svcName reset= 86400 actions= restart/1000/restart/5000/restart/10000 2>&1
Ok '已配置崩溃自动重启（1s / 5s / 10s）'

# ---------- 4. 还原配置与启动 ----------
Write-Host ""
Write-Host "[4/4] 还原模块配置并启动"
$regBak = Join-Path $root 'Data\registry-backup.reg'
if ((Test-Path -LiteralPath $regBak) -and -not (Test-Path 'HKLM:\SOFTWARE\NovaEngine\Engine\Mods')) {
    $null = & reg.exe import $regBak 2>&1
    if ($LASTEXITCODE -eq 0) { Ok '已从 registry-backup.reg 还原模块启用状态与个性化设置' }
    else { Warn '注册表还原失败，模块可能需要重新启用' }
}
else {
    if (Test-Path 'HKLM:\SOFTWARE\NovaEngine\Engine\Mods') { Ok '注册表中已有模块配置，跳过还原（不覆盖现有设置）' }
    else { Warn "未找到 $regBak，模块启用状态需手工重设" }
}

try { Start-Service -Name $svcName -ErrorAction Stop; Ok '服务已启动' }
catch { Bad "服务启动失败: $($_.Exception.Message)" }

Start-Sleep -Seconds 2
$st = Get-Service -Name $svcName -ErrorAction SilentlyContinue
Write-Host ""
if ($st -and $st.Status -eq 'Running') {
    Write-Host "装配完成：Nova Engine 服务运行中（SCM 名 $svcName），模块数据位于 $root\Data\Engine" -ForegroundColor Green
    Write-Host "提示：已运行的进程需要重启（或重启系统）才会加载新位置的模块。" -ForegroundColor Gray
    Write-Host "提示：服务已改为手动启动，以后开 Nova 才拉起来，关掉 Nova 会连带卸载所有模块。" -ForegroundColor Gray
}
else {
    Write-Host "装配未完全成功，服务状态: $($st.Status)" -ForegroundColor Red
    exit 1
}

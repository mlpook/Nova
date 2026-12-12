param(
    [Parameter(Mandatory=$true)][string]$OutputDirectory,
    [ValidateSet('32','64','Both')][string]$Architecture = 'Both',
    [switch]$IncludeVerification
)
$ErrorActionPreference = 'Stop'
$output = [IO.Path]::GetFullPath($OutputDirectory)
$source = $PSScriptRoot
if ($output.Contains('"') -or $source.Contains('"')) { throw 'Build paths cannot contain double quotes.' }
New-Item -ItemType Directory -Force -Path $output | Out-Null
$install = 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools'
if (-not (Test-Path -LiteralPath (Join-Path $install 'VC\Auxiliary\Build\vcvarsall.bat'))) {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path -LiteralPath $vswhere) {
        $install = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    }
    if (-not $install -and (Test-Path -LiteralPath 'C:\BuildTools\VC\Auxiliary\Build\vcvarsall.bat')) {
        $install = 'C:\BuildTools'
    }
}
$vcvars = Join-Path $install 'VC\Auxiliary\Build\vcvarsall.bat'
if (-not (Test-Path -LiteralPath $vcvars)) { throw 'Existing MSVC x86/x64 build tools are required; this script does not install them.' }
$bitsList = if ($Architecture -eq 'Both') { @('32','64') } else { @($Architecture) }
foreach ($bits in $bitsList) {
    $build = Join-Path $output "minimize-host-build-$bits"
    $buildLog = Join-Path $output "minimize-host-build-$bits.log"
    $machine = if ($bits -eq '32') { 'x86' } else { 'x64' }
    $testing = if ($IncludeVerification) { 'ON' } else { 'OFF' }
    $targets = if ($IncludeVerification) { 'LumeMinimizeHost lume-minimize-animation-runtime-test' } else { 'LumeMinimizeHost' }
    New-Item -ItemType Directory -Force -Path $build | Out-Null
    $sdkRoot = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits/10'
    $sdkVer = (Get-ChildItem (Join-Path $sdkRoot 'Include') -Directory -ErrorAction SilentlyContinue | Where-Object { Test-Path (Join-Path $_.FullName 'um/Windows.h') } | Sort-Object { [version]$_.Name } -Descending | Select-Object -First 1).Name
    $sdkBin = Join-Path $sdkRoot ("bin/" + $sdkVer + "/" + $machine)
    $sdkBinFwd = $sdkBin -replace '\\','/'
    $runner = Join-Path $build 'run-build.cmd'
    $batch = @(
        '@echo off',
        ('call "' + $vcvars + '" ' + $machine + ' >nul || exit /b 1'),
        ('set "PATH=' + $sdkBin + ';%PATH%"'),
        ('set "WindowsSdkDir=' + $sdkRoot + '\"'),
        ('set "WindowsSDKVersion=' + $sdkVer + '\"'),
        ('set "INCLUDE=' + $sdkRoot + '/Include/' + $sdkVer + '/ucrt;' + $sdkRoot + '/Include/' + $sdkVer + '/shared;' + $sdkRoot + '/Include/' + $sdkVer + '/um;%INCLUDE%"'),
        ('set "LIB=' + $sdkRoot + '/Lib/' + $sdkVer + '/ucrt/' + $machine + ';' + $sdkRoot + '/Lib/' + $sdkVer + '/um/' + $machine + ';%LIB%"'),
        'set "VSLANG=1033"',
        ('cmake -S "' + $source + '" -B "' + $build + '" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=cl -DCMAKE_MT="' + $sdkBinFwd + '/mt.exe" -DCMAKE_RC_COMPILER="' + $sdkBinFwd + '/rc.exe" -DBUILD_TESTING=' + $testing + ' || exit /b 1'),
        ('cmake --build "' + $build + '" --target ' + $targets + ' --parallel 2 || exit /b 1')
    )
    Set-Content -LiteralPath $runner -Value $batch -Encoding OEM
    & $env:COMSPEC /d /c "`"$runner`"" *> $buildLog
    if ($LASTEXITCODE -ne 0) {
        Get-Content -LiteralPath $buildLog -Tail 50
        throw "Minimize animation $bits-bit build failed. Full log: $buildLog"
    }
    foreach ($file in @("LumeMinimizeHost$bits.exe","LumeMinimizeHook$bits.dll")) {
        $built = Join-Path $build $file
        if (-not (Test-Path -LiteralPath $built -PathType Leaf)) { throw "Missing build output: $built" }
        Copy-Item -LiteralPath $built -Destination (Join-Path $output $file) -Force
    }
    if ($IncludeVerification) {
        Copy-Item -LiteralPath (Join-Path $build 'lume-minimize-animation-runtime-test.exe') `
            -Destination (Join-Path $output "minimize-runtime-test$bits.exe") -Force
    }
    Write-Host "Built minimize animation $bits-bit Host/Hook. Log: $buildLog"
}
Copy-Item -LiteralPath (Join-Path $source 'NOTICE.md') -Destination (Join-Path $output 'LumeMinimize.NOTICE.md') -Force
Copy-Item -LiteralPath (Join-Path $source 'SOURCES.md') -Destination (Join-Path $output 'LumeMinimize.SOURCES.md') -Force

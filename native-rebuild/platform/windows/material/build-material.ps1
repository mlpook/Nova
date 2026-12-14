param([Parameter(Mandatory=$true)][string]$OutputDirectory)
$ErrorActionPreference='Stop'
$installation='C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools'
if(-not (Test-Path (Join-Path $installation 'VC/Auxiliary/Build/vcvarsall.bat'))){throw 'MSVC x64 Build Tools are required for the C++/WinRT material module.'}
$version=(Get-Content (Join-Path $installation 'VC/Auxiliary/Build/Microsoft.VCToolsVersion.default.txt')).Trim()
$msvc=Join-Path $installation "VC/Tools/MSVC/$version"
$sdk=Join-Path ${env:ProgramFiles(x86)} 'Windows Kits/10'
$sdkVersion=(Get-ChildItem (Join-Path $sdk Include) -Directory | Where-Object {Test-Path (Join-Path $_.FullName 'cppwinrt/winrt/Windows.Graphics.Capture.h')} | Sort-Object {[version]$_.Name} -Descending | Select-Object -First 1).Name
if(!$sdkVersion){throw 'Windows SDK with C++/WinRT capture headers is required.'}
$output=[IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Force $output | Out-Null
$savedInclude=$env:INCLUDE;$savedLib=$env:LIB;$savedPath=$env:PATH
try {
  $env:INCLUDE="$msvc/include;$sdk/Include/$sdkVersion/ucrt;$sdk/Include/$sdkVersion/shared;$sdk/Include/$sdkVersion/um;$sdk/Include/$sdkVersion/winrt;$sdk/Include/$sdkVersion/cppwinrt"
  $env:LIB="$msvc/lib/x64;$sdk/Lib/$sdkVersion/ucrt/x64;$sdk/Lib/$sdkVersion/um/x64"
  $env:PATH="$msvc/bin/Hostx64/x64;$savedPath"
  & "$msvc/bin/Hostx64/x64/cl.exe" /nologo /MT /O2 /std:c++20 /EHsc /W3 /DNOMINMAX /utf-8 "/Fo$output/compile-material-shaders.obj" "/Fe$output/compile-material-shaders.exe" "$PSScriptRoot/compile-material-shaders.cpp" /link d3dcompiler.lib
  if($LASTEXITCODE){throw "MSVC material shader compiler build failed ($LASTEXITCODE)."}
  & "$output/compile-material-shaders.exe" "$output/material-shader-bytecode.h"
  if($LASTEXITCODE){throw "Material shader compilation failed ($LASTEXITCODE)."}
  # The module ships beside the application and shows up in Explorer, so it
  # carries the same mark instead of the default library placeholder.
  $resource="$PSScriptRoot/../lume_app.rc"
  & "$sdk/bin/$sdkVersion/x64/rc.exe" /nologo "/fo$output/material_engine.res" $resource
  if($LASTEXITCODE){throw "Material icon resource build failed ($LASTEXITCODE)."}
  & "$msvc/bin/Hostx64/x64/cl.exe" /nologo /LD /MT /O2 /std:c++20 /EHsc /W3 /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /Zc:__cplusplus /utf-8 "/I$output" "/Fo$output/material_engine.obj" "/Fe$output/LumeGlass.dll" "$PSScriptRoot/material_engine.cpp" /link "$output/material_engine.res" user32.lib gdi32.lib comctl32.lib dwmapi.lib windowsapp.lib runtimeobject.lib "/IMPLIB:$output/LumeGlass.lib"
  if($LASTEXITCODE){throw "MSVC material build failed ($LASTEXITCODE)."}
  Copy-Item -LiteralPath "$PSScriptRoot/LumeGlass.NOTICE" -Destination "$output/LumeGlass.NOTICE"
} finally {$env:INCLUDE=$savedInclude;$env:LIB=$savedLib;$env:PATH=$savedPath}

param(
    [switch]$DebugView
)
$ErrorActionPreference = 'Stop'
$env:LOOPUI_LLVM_ROOT = 'D:\tools\llvm'
$env:LOOPUI_MSVC_ROOT = 'D:\VisualStudio\VC\Tools\MSVC\14.51.36231'
$env:LOOPUI_CMAKE     = 'D:\tools\cmake\bin\cmake.exe'
$env:LOOPUI_NINJA     = 'D:\tools\ninja\ninja.exe'
$loopuiExe            = Join-Path $env:LOCALAPPDATA 'loopui\bin\loopui.exe'
$env:PATH             = "D:\tools\llvm\bin;D:\tools\cmake\bin;D:\tools\ninja;$env:PATH"

Set-Location $PSScriptRoot

if ($DebugView) {
    & $loopuiExe start
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & $loopuiExe view
    exit $LASTEXITCODE
}

$relExe = Get-ChildItem -Path (Join-Path $PSScriptRoot 'build') -Filter 'EndfieldTradeHUD.exe' -Recurse -ErrorAction SilentlyContinue |
    Where-Object { $_.FullName -match '\\Release\\' } |
    Select-Object -First 1

if (-not $relExe) {
    Write-Host "[Build] Building Release executable..."
    & $loopuiExe build --config Release
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    $relExe = Get-ChildItem -Path (Join-Path $PSScriptRoot 'build') -Filter 'EndfieldTradeHUD.exe' -Recurse |
        Where-Object { $_.FullName -match '\\Release\\' } |
        Select-Object -First 1
}

Write-Host "[Launch] $($relExe.FullName)"
Start-Process -FilePath $relExe.FullName

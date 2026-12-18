param(
    [switch]$DebugView
)
$ErrorActionPreference = 'Stop'

# Portable Windows toolchain discovery (respects existing environment variables; falls back cleanly to system PATH)
if (-not $env:LOOPUI_LLVM_ROOT -and (Test-Path 'D:\tools\llvm')) {
    $env:LOOPUI_LLVM_ROOT = 'D:\tools\llvm'
}
if (-not $env:LOOPUI_MSVC_ROOT) {
    if (Test-Path 'D:\VisualStudio\VC\Tools\MSVC\14.51.36231') {
        $env:LOOPUI_MSVC_ROOT = 'D:\VisualStudio\VC\Tools\MSVC\14.51.36231'
    } elseif (Test-Path 'D:\VisualStudio\VC\Tools\MSVC') {
        $latestMsvc = Get-ChildItem 'D:\VisualStudio\VC\Tools\MSVC' -Directory | Sort-Object Name -Descending | Select-Object -First 1
        if ($latestMsvc) { $env:LOOPUI_MSVC_ROOT = $latestMsvc.FullName }
    }
}
if (-not $env:LOOPUI_CMAKE -and (Test-Path 'D:\tools\cmake\bin\cmake.exe')) {
    $env:LOOPUI_CMAKE = 'D:\tools\cmake\bin\cmake.exe'
}
if (-not $env:LOOPUI_NINJA -and (Test-Path 'D:\tools\ninja\ninja.exe')) {
    $env:LOOPUI_NINJA = 'D:\tools\ninja\ninja.exe'
}

$extraPathDirs = @()
if ($env:LOOPUI_LLVM_ROOT -and (Test-Path (Join-Path $env:LOOPUI_LLVM_ROOT 'bin'))) {
    $extraPathDirs += (Join-Path $env:LOOPUI_LLVM_ROOT 'bin')
}
if ($env:LOOPUI_CMAKE -and (Test-Path $env:LOOPUI_CMAKE)) {
    $extraPathDirs += (Split-Path -Parent $env:LOOPUI_CMAKE)
}
if ($env:LOOPUI_NINJA -and (Test-Path $env:LOOPUI_NINJA)) {
    $extraPathDirs += (Split-Path -Parent $env:LOOPUI_NINJA)
}
$localLoopuiDir = Join-Path $env:LOCALAPPDATA 'loopui\bin'
if (Test-Path $localLoopuiDir) {
    $extraPathDirs += $localLoopuiDir
}
if ($extraPathDirs.Count -gt 0) {
    $env:PATH = ($extraPathDirs -join ';') + ';' + $env:PATH
}

$localLoopuiExe = Join-Path $localLoopuiDir 'loopui.exe'
$loopuiExe = if (Test-Path $localLoopuiExe) { $localLoopuiExe } else { 'loopui' }

Set-Location $PSScriptRoot

if ($DebugView) {
    & $loopuiExe start
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & $loopuiExe view
    exit $LASTEXITCODE
}

$relExe = Get-ChildItem -Path (Join-Path $PSScriptRoot 'build') -Filter 'EndfieldTradeHUD.exe' -Recurse -ErrorAction SilentlyContinue |
    Where-Object { $_.FullName -match '[\\/]Release[\\/]' } |
    Select-Object -First 1

if (-not $relExe) {
    Write-Host "[Build] Building Release executable..."
    & $loopuiExe build --config Release
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    $relExe = Get-ChildItem -Path (Join-Path $PSScriptRoot 'build') -Filter 'EndfieldTradeHUD.exe' -Recurse |
        Where-Object { $_.FullName -match '[\\/]Release[\\/]' } |
        Select-Object -First 1
}

# Ensure authored typography is staged beside Release EndfieldTradeHUD.exe when local font sources are available
$relFontsDir = Join-Path $relExe.DirectoryName 'assets\fonts'
if (-not (Test-Path (Join-Path $relFontsDir 'NotoSansSC.ttf'))) {
    $fontSrcDir = if ($env:ENDFIELD_FONTS_DIR -and (Test-Path $env:ENDFIELD_FONTS_DIR)) {
        $env:ENDFIELD_FONTS_DIR
    } elseif (Test-Path (Join-Path $PSScriptRoot 'assets\fonts\NotoSansSC.ttf')) {
        Join-Path $PSScriptRoot 'assets\fonts'
    } elseif (Test-Path 'D:\github\EndfieldHUD\Resources\Fonts') {
        'D:\github\EndfieldHUD\Resources\Fonts'
    } else {
        $null
    }

    if ($fontSrcDir) {
        New-Item -ItemType Directory -Path $relFontsDir -Force | Out-Null
        $fontFiles = @(
            'HarmonyOS_Sans_Light.ttf',
            'HarmonyOS_Sans_Regular.ttf',
            'HarmonyOS_Sans_Medium.ttf',
            'HarmonyOS_Sans_Bold.ttf',
            'HarmonyOS-Sans-LICENSE.txt',
            'NotoSansSC.ttf',
            'NotoSansSC-OFL.txt'
        )
        foreach ($ff in $fontFiles) {
            $srcPath = Join-Path $fontSrcDir $ff
            if (Test-Path $srcPath) {
                Copy-Item -Path $srcPath -Destination (Join-Path $relFontsDir $ff) -Force
            }
        }
    }
}

Write-Host "[Launch] $($relExe.FullName)"
Start-Process -FilePath $relExe.FullName -WorkingDirectory $relExe.DirectoryName

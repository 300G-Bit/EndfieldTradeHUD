param(
    [string]$Version = '0.1.0',
    [string]$FontsSourceDir = ''
)
$ErrorActionPreference = 'Stop'

$repoRoot = Split-Path -Parent $PSScriptRoot
Set-Location $repoRoot

# Portable Windows toolchain discovery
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

# Resolve bundled typography source directory
if (-not $FontsSourceDir) {
    if ($env:ENDFIELD_FONTS_DIR -and (Test-Path $env:ENDFIELD_FONTS_DIR)) {
        $FontsSourceDir = $env:ENDFIELD_FONTS_DIR
    } elseif (Test-Path (Join-Path $repoRoot 'assets\fonts\NotoSansSC.ttf')) {
        $FontsSourceDir = Join-Path $repoRoot 'assets\fonts'
    } elseif (Test-Path 'D:\github\EndfieldHUD\Resources\Fonts') {
        $FontsSourceDir = 'D:\github\EndfieldHUD\Resources\Fonts'
    } else {
        throw "Bundled font directory not found. Set -FontsSourceDir or `$env:ENDFIELD_FONTS_DIR to a folder containing HarmonyOS_Sans_*.ttf and NotoSansSC.ttf."
    }
}

$requiredFontFiles = @(
    'HarmonyOS_Sans_Light.ttf',
    'HarmonyOS_Sans_Regular.ttf',
    'HarmonyOS_Sans_Medium.ttf',
    'HarmonyOS_Sans_Bold.ttf',
    'HarmonyOS-Sans-LICENSE.txt',
    'NotoSansSC.ttf',
    'NotoSansSC-OFL.txt'
)
foreach ($ff in $requiredFontFiles) {
    $fp = Join-Path $FontsSourceDir $ff
    if (-not (Test-Path $fp)) {
        throw "Required release font asset missing: $fp"
    }
}

Write-Host "[1/5] Stopping active LoopUI session (if any)..."
$ErrorActionPreference = 'Continue'
& $loopuiExe stop 2>&1 | Out-Null
$ErrorActionPreference = 'Stop'

Write-Host "[2/5] Building standalone Release binary (AutomationMode::Off under NDEBUG)..."
& $loopuiExe build --config Release
if ($LASTEXITCODE -ne 0) {
    throw "Release build failed with exit code $LASTEXITCODE"
}

$relNinja = Get-ChildItem -Path (Join-Path $repoRoot 'build') -Recurse -Filter 'impl-Release.ninja' -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $relNinja) {
    $relNinja = Get-ChildItem -Path (Join-Path $repoRoot 'build') -Recurse -Filter 'build-Release.ninja' -ErrorAction SilentlyContinue | Select-Object -First 1
}
if (-not $relNinja) {
    throw "Release ninja manifest not found under build/"
}
$hasNdebug = Select-String -Path $relNinja.FullName -Pattern 'NDEBUG' -SimpleMatch
if ($null -eq $hasNdebug) {
    throw "Security/Packaging violation: NDEBUG not enabled in $($relNinja.FullName) (automation would remain enabled)!"
}

$exeItem = Get-ChildItem -Path (Join-Path $repoRoot 'build') -Recurse -Filter 'EndfieldTradeHUD.exe' |
    Where-Object { $_.FullName -match '[\\/]Release[\\/]' } |
    Select-Object -First 1
if (-not $exeItem) {
    throw "Release EndfieldTradeHUD.exe not found under build/"
}

$prodVer = $exeItem.VersionInfo.ProductVersion
$fileVer = $exeItem.VersionInfo.FileVersion
Write-Host ("  Verified binary: {0} ({1:N0} bytes, ProductVersion={2}, FileVersion={3})" -f $exeItem.FullName, $exeItem.Length, $prodVer, $fileVer)
if ($prodVer -ne $Version) {
    throw "VersionInfo mismatch: expected ProductVersion='$Version', got '$prodVer'"
}

# Sync fonts beside build/.../Release/EndfieldTradeHUD.exe for local .\run.ps1 parity
$localRelFonts = Join-Path $exeItem.DirectoryName 'assets\fonts'
New-Item -ItemType Directory -Path $localRelFonts -Force | Out-Null
foreach ($ff in $requiredFontFiles) {
    Copy-Item -Path (Join-Path $FontsSourceDir $ff) -Destination (Join-Path $localRelFonts $ff) -Force
}

Write-Host "[3/5] Staging portable release folder..."
$pkgName = "EndfieldTradeHUD-v$Version-windows-x64"
$distDir = Join-Path $repoRoot 'dist'
$stageDir = Join-Path $distDir $pkgName
$zipPath = Join-Path $distDir "$pkgName.zip"
$shaPath = Join-Path $distDir 'SHA256SUMS.txt'

if (Test-Path $stageDir) { Remove-Item -Path $stageDir -Recurse -Force }
if (Test-Path $zipPath)  { Remove-Item -Path $zipPath -Force }
if (Test-Path $shaPath)  { Remove-Item -Path $shaPath -Force }

$stageFontsDir = Join-Path $stageDir 'assets\fonts'
New-Item -ItemType Directory -Path $stageFontsDir -Force | Out-Null

Copy-Item -Path $exeItem.FullName -Destination (Join-Path $stageDir 'EndfieldTradeHUD.exe') -Force
foreach ($doc in @('README.md', 'README.zh-CN.md', 'CHANGELOG.md', 'LICENSE')) {
    $docSrc = Join-Path $repoRoot $doc
    if (-not (Test-Path $docSrc)) { throw "Missing required root doc: $docSrc" }
    Copy-Item -Path $docSrc -Destination (Join-Path $stageDir $doc) -Force
}
foreach ($ff in $requiredFontFiles) {
    Copy-Item -Path (Join-Path $FontsSourceDir $ff) -Destination (Join-Path $stageFontsDir $ff) -Force
}

$strayPdbs = Get-ChildItem -Path $stageDir -Recurse -Filter '*.pdb' -ErrorAction SilentlyContinue
if ($strayPdbs) {
    throw "Packaging error: .pdb debug symbols must not be staged in release directory!"
}

Write-Host "[4/5] Compressing portable archive $zipPath ..."
Compress-Archive -Path (Join-Path $stageDir '*') -DestinationPath $zipPath -CompressionLevel Optimal -Force

$zipItem = Get-Item $zipPath
$zipHash = (Get-FileHash -Path $zipPath -Algorithm SHA256).Hash.ToLowerInvariant()
$exeHash = (Get-FileHash -Path (Join-Path $stageDir 'EndfieldTradeHUD.exe') -Algorithm SHA256).Hash.ToLowerInvariant()

Write-Host "[5/5] Writing SHA256SUMS.txt..."
$shaLines = @(
    "$zipHash  $($zipItem.Name)",
    "$exeHash  EndfieldTradeHUD.exe"
)
[System.IO.File]::WriteAllLines($shaPath, $shaLines, (New-Object System.Text.UTF8Encoding($false)))

Write-Host "`n=== PACKAGE READY ==="
Write-Host ("Archive : {0} ({1:N0} bytes)" -f $zipItem.FullName, $zipItem.Length)
Write-Host ("SHA256  : {0}  {1}" -f $zipHash, $zipItem.Name)
Write-Host ("EXE SHA : {0}  EndfieldTradeHUD.exe" -f $exeHash)

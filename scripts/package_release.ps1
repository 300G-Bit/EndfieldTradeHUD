param(
    [string]$Version = '0.2.0',
    [string]$FontsSourceDir = ''
)
$ErrorActionPreference = 'Stop'

$repoRoot = Split-Path -Parent $PSScriptRoot
Set-Location $repoRoot

# 1. Portable Windows toolchain discovery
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
$loopuiExe   = if (Test-Path $localLoopuiExe) { $localLoopuiExe } else { 'loopui' }
$clangClExe  = Join-Path $env:LOOPUI_LLVM_ROOT 'bin\clang-cl.exe'
$lldLinkExe  = Join-Path $env:LOOPUI_LLVM_ROOT 'bin\lld-link.exe'
$llvmRcExe   = Join-Path $env:LOOPUI_LLVM_ROOT 'bin\llvm-rc.exe'
$readObjExe  = Join-Path $env:LOOPUI_LLVM_ROOT 'bin\llvm-readobj.exe'

# 2. Resolve bundled typography source directory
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
$env:ENDFIELD_FONTS_DIR = $FontsSourceDir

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

Write-Host "[1/6] Stopping active LoopUI session (if any)..."
$ErrorActionPreference = 'Continue'
& $loopuiExe stop 2>&1 | Out-Null
$ErrorActionPreference = 'Stop'

# Force CMake reconfigure if EndfieldTradeHUD.loopui.rc does not yet embed RCDATA fonts
$genRc = Get-ChildItem -Path (Join-Path $repoRoot 'build') -Recurse -Filter 'EndfieldTradeHUD.loopui.rc' -ErrorAction SilentlyContinue | Select-Object -First 1
if ($genRc) {
    $rcTxt = Get-Content $genRc.FullName -Raw
    if ($rcTxt -notmatch 'NotoSansSC\.ttf') {
        $cmakeCache = Join-Path $genRc.DirectoryName 'CMakeCache.txt'
        if (Test-Path $cmakeCache) {
            & $env:LOOPUI_CMAKE -S $repoRoot -B $genRc.DirectoryName "-DENDFIELD_FONTS_DIR=$FontsSourceDir"
            if ($LASTEXITCODE -ne 0) { throw "CMake reconfigure for embedded fonts failed!" }
        }
    }
}

Write-Host "[2/6] Building pure native single-file Release binary (embedded RCDATA fonts + NDEBUG)..."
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
if ($null -eq (Select-String -Path $relNinja.FullName -Pattern 'NDEBUG' -SimpleMatch)) {
    throw "Security/Packaging violation: NDEBUG not enabled in $($relNinja.FullName)!"
}
if ($null -eq (Select-String -Path $relNinja.FullName -Pattern 'ENDFIELD_EMBEDDED_FONTS=1' -SimpleMatch)) {
    throw "Packaging violation: ENDFIELD_EMBEDDED_FONTS=1 not active in Release build!"
}

$exeItem = Get-ChildItem -Path (Join-Path $repoRoot 'build') -Recurse -Filter 'EndfieldTradeHUD.exe' |
    Where-Object { $_.FullName -match '[\\/]Release[\\/]' } |
    Select-Object -First 1
if (-not $exeItem) {
    throw "Release EndfieldTradeHUD.exe not found under build/"
}
if ($exeItem.Length -lt 15MB) {
    throw "Packaging violation: EndfieldTradeHUD.exe is $($exeItem.Length) bytes (< 15 MB) — embedded .ttf resources missing!"
}

$prodVer = $exeItem.VersionInfo.ProductVersion
$fileVer = $exeItem.VersionInfo.FileVersion
Write-Host ("  Verified native single-file EXE: {0} ({1:N0} bytes, ProductVersion={2}, FileVersion={3})" -f $exeItem.FullName, $exeItem.Length, $prodVer, $fileVer)
if ($prodVer -ne $Version) {
    throw "VersionInfo mismatch: expected ProductVersion='$Version', got '$prodVer'"
}

$distDir = Join-Path $repoRoot 'dist'
New-Item -ItemType Directory -Path $distDir -Force | Out-Null

$pkgBase        = "EndfieldTradeHUD-v$Version-windows-x64"
$nativeExePath  = Join-Path $distDir "$pkgBase.exe"
$standalonePath = Join-Path $distDir "$pkgBase-standalone.exe"
$zipPath        = Join-Path $distDir "$pkgBase.zip"
$shaPath        = Join-Path $distDir 'SHA256SUMS.txt'
$stageDir       = Join-Path $distDir "_stage_$pkgBase"

foreach ($p in @($nativeExePath, $standalonePath, $zipPath, $shaPath)) {
    if (Test-Path $p) { Remove-Item -Path $p -Force }
}
if (Test-Path $stageDir) { Remove-Item -Path $stageDir -Recurse -Force }

Write-Host "[3/6] Publishing Edition 1 (Pure Native Single-File EXE) -> $nativeExePath ..."
Copy-Item -Path $exeItem.FullName -Destination $nativeExePath -Force

Write-Host "[4/6] Building Edition 2 (Self-Contained Bare-System Single-File EXE) -> $standalonePath ..."
# Discover MSVC Redistributable x64 CRT directory
$vcRoot = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $env:LOOPUI_MSVC_ROOT)) # ...\VC
$redistSearchRoots = @()
if ($vcRoot -and (Test-Path (Join-Path $vcRoot 'Redist\MSVC'))) {
    $redistSearchRoots += (Join-Path $vcRoot 'Redist\MSVC')
}
if (Test-Path 'D:\VisualStudio\VC\Redist\MSVC') {
    $redistSearchRoots += 'D:\VisualStudio\VC\Redist\MSVC'
}
$crtDir = $null
foreach ($rr in $redistSearchRoots) {
    $cand = Get-ChildItem -Path $rr -Recurse -Filter 'vcruntime140.dll' -ErrorAction SilentlyContinue |
        Where-Object { $_.FullName -match '[\\/]x64[\\/]Microsoft\.VC\d+\.CRT[\\/]' -and $_.FullName -notmatch 'onecore' } |
        Sort-Object FullName -Descending |
        Select-Object -First 1
    if ($cand) { $crtDir = $cand.DirectoryName; break }
}
if (-not $crtDir) {
    throw "MSVC Redistributable x64 CRT directory (Microsoft.VC*.CRT) not found!"
}

function Get-PeImportedDllNames([string]$pePath) {
    $out = & $readObjExe --coff-imports $pePath 2>&1
    if ($LASTEXITCODE -ne 0) { throw "llvm-readobj failed on $pePath" }
    $names = @()
    foreach ($line in $out) {
        if ($line -match '^\s*Name:\s*(\S+\.dll)\s*$') {
            $names += $Matches[1]
        }
    }
    return $names
}

# Transitively collect all imported Microsoft VC CRT DLLs from $crtDir
$crtDllMap = @{}
foreach ($f in (Get-ChildItem -Path $crtDir -Filter '*.dll')) {
    $crtDllMap[$f.Name.ToLowerInvariant()] = $f.FullName
}
$selectedCrtDlls = [System.Collections.Generic.Dictionary[string, string]]::new()
$queue = [System.Collections.Generic.Queue[string]]::new()
foreach ($imp in (Get-PeImportedDllNames $nativeExePath)) {
    $k = $imp.ToLowerInvariant()
    if ($crtDllMap.ContainsKey($k) -and -not $selectedCrtDlls.ContainsKey($k)) {
        $selectedCrtDlls[$k] = $crtDllMap[$k]
        $queue.Enqueue($crtDllMap[$k])
    }
}
while ($queue.Count -gt 0) {
    $curDll = $queue.Dequeue()
    foreach ($imp in (Get-PeImportedDllNames $curDll)) {
        $k = $imp.ToLowerInvariant()
        if ($crtDllMap.ContainsKey($k) -and -not $selectedCrtDlls.ContainsKey($k)) {
            $selectedCrtDlls[$k] = $crtDllMap[$k]
            $queue.Enqueue($crtDllMap[$k])
        }
    }
}
if ($selectedCrtDlls.Count -eq 0) {
    throw "Expected dynamic VC CRT imports on EndfieldTradeHUD.exe, found 0!"
}
Write-Host ("  Bundling {0} MSVC x64 CRT DLLs from {1}: {2}" -f $selectedCrtDlls.Count, $crtDir, (($selectedCrtDlls.Values | ForEach-Object { Split-Path -Leaf $_ }) -join ', '))

# Build uncompressed archive stream in memory: [u32 FileCount] + entries of [u32 NameLen][utf8 Name][u64 DataLen][u8 Data]
$bundleEntries = [System.Collections.Generic.List[object]]::new()
$bundleEntries.Add([PSCustomObject]@{ Name = 'EndfieldTradeHUD.exe'; Path = $nativeExePath })
foreach ($kv in ($selectedCrtDlls.GetEnumerator() | Sort-Object Key)) {
    $leaf = Split-Path -Leaf $kv.Value
    $bundleEntries.Add([PSCustomObject]@{ Name = $leaf; Path = $kv.Value })
}
$bundleEntries.Add([PSCustomObject]@{ Name = 'LICENSE'; Path = (Join-Path $repoRoot 'LICENSE') })
$bundleEntries.Add([PSCustomObject]@{ Name = 'HarmonyOS-Sans-LICENSE.txt'; Path = (Join-Path $FontsSourceDir 'HarmonyOS-Sans-LICENSE.txt') })
$bundleEntries.Add([PSCustomObject]@{ Name = 'NotoSansSC-OFL.txt'; Path = (Join-Path $FontsSourceDir 'NotoSansSC-OFL.txt') })

$msRaw = [System.IO.MemoryStream]::new()
$bwRaw = [System.IO.BinaryWriter]::new($msRaw, [System.Text.Encoding]::UTF8, $true)
$bwRaw.Write([uint32]$bundleEntries.Count)
foreach ($entry in $bundleEntries) {
    $nameBytes = [System.Text.Encoding]::UTF8.GetBytes([string]$entry.Name)
    $fileBytes = [System.IO.File]::ReadAllBytes([string]$entry.Path)
    $bwRaw.Write([uint32]$nameBytes.Length)
    $bwRaw.Write($nameBytes)
    $bwRaw.Write([uint64]$fileBytes.Length)
    $bwRaw.Write($fileBytes)
}
$bwRaw.Flush()
$bwRaw.Dispose()
$uncompressedBytes = $msRaw.ToArray()
$msRaw.Dispose()

$sha256Obj = [System.Security.Cryptography.SHA256]::Create()
$bundleHashFull = ([System.BitConverter]::ToString($sha256Obj.ComputeHash($uncompressedBytes))).Replace('-', '').ToLowerInvariant()
$sha256Obj.Dispose()
$bundleHash16 = $bundleHashFull.Substring(0, 16)

if (-not ('Win32CabinetLzms' -as [type])) {
    Add-Type @"
using System;
using System.Runtime.InteropServices;

public static class Win32CabinetLzms {
    private const uint COMPRESS_ALGORITHM_LZMS = 5;

    [DllImport("cabinet.dll", SetLastError = true)]
    private static extern bool CreateCompressor(uint Algorithm, IntPtr AllocationRoutines, out IntPtr CompressorHandle);

    [DllImport("cabinet.dll", SetLastError = true)]
    private static extern bool Compress(IntPtr CompressorHandle, byte[] UncompressedData, UIntPtr UncompressedDataSize,
        byte[] CompressedBuffer, UIntPtr CompressedBufferSize, out UIntPtr CompressedDataSize);

    [DllImport("cabinet.dll", SetLastError = true)]
    private static extern bool CloseCompressor(IntPtr CompressorHandle);

    public static byte[] CompressLzms(byte[] input) {
        IntPtr hComp = IntPtr.Zero;
        if (!CreateCompressor(COMPRESS_ALGORITHM_LZMS, IntPtr.Zero, out hComp)) {
            throw new InvalidOperationException("CreateCompressor(LZMS) failed: " + Marshal.GetLastWin32Error());
        }
        try {
            UIntPtr needed = UIntPtr.Zero;
            Compress(hComp, input, (UIntPtr)(ulong)input.LongLength, null, UIntPtr.Zero, out needed);
            ulong cap = (ulong)needed + 4096UL;
            byte[] buf = new byte[cap];
            UIntPtr actual = UIntPtr.Zero;
            if (!Compress(hComp, input, (UIntPtr)(ulong)input.LongLength, buf, (UIntPtr)cap, out actual)) {
                throw new InvalidOperationException("Compress(LZMS) failed: " + Marshal.GetLastWin32Error());
            }
            byte[] trimmed = new byte[(ulong)actual];
            Buffer.BlockCopy(buf, 0, trimmed, 0, trimmed.Length);
            return trimmed;
        } finally {
            CloseCompressor(hComp);
        }
    }
}
"@
}

$compressedBytes = [Win32CabinetLzms]::CompressLzms($uncompressedBytes)
Write-Host ("  LZMS compressed runtime bundle (hash={0}): {1:N0} -> {2:N0} bytes ({3:F1}%)" -f $bundleHash16, $uncompressedBytes.LongLength, $compressedBytes.LongLength, (($compressedBytes.LongLength * 100.0) / $uncompressedBytes.LongLength))

$tmpBuildDir = Join-Path $repoRoot 'build\standalone_pkg'
if (Test-Path $tmpBuildDir) { Remove-Item -Path $tmpBuildDir -Recurse -Force }
New-Item -ItemType Directory -Path $tmpBuildDir -Force | Out-Null

try {
    $payloadPath = Join-Path $tmpBuildDir 'payload.bin'
    $fsPay = [System.IO.File]::Open($payloadPath, [System.IO.FileMode]::Create, [System.IO.FileAccess]::Write)
    $bwPay = [System.IO.BinaryWriter]::new($fsPay)
    $bwPay.Write([System.Text.Encoding]::ASCII.GetBytes('EFHUDLZ1'))
    $bwPay.Write([System.Text.Encoding]::ASCII.GetBytes($bundleHash16))
    $bwPay.Write([uint64]$uncompressedBytes.LongLength)
    $bwPay.Write($compressedBytes)
    $bwPay.Flush()
    $bwPay.Dispose()
    $fsPay.Dispose()

    # Resolve LoopUI manifest & Windows Kits SDK include/lib paths
    $loopuiJson = Get-Content (Join-Path $repoRoot 'loopui.json') -Raw | ConvertFrom-Json
    $loopuiSdkDir = if ($loopuiJson.sdk -and $loopuiJson.sdk.path) { [string]$loopuiJson.sdk.path } elseif ($loopuiJson.sdk -is [string]) { $loopuiJson.sdk } else { 'D:\github\Agent\loopui' }
    $manifestPath = Join-Path $loopuiSdkDir 'cmake\windows\LoopUIApp.manifest'
    if (-not (Test-Path $manifestPath)) { throw "LoopUIApp.manifest not found at $manifestPath" }

    $winKitsRoot = 'C:\Program Files (x86)\Windows Kits\10'
    if (-not (Test-Path $winKitsRoot) -and (Test-Path 'D:\Windows Kits\10')) { $winKitsRoot = 'D:\Windows Kits\10' }
    $sdkVerDir = Get-ChildItem (Join-Path $winKitsRoot 'Include') -Directory |
        Where-Object { Test-Path (Join-Path $_.FullName 'um\windows.h') } |
        Sort-Object Name -Descending |
        Select-Object -First 1
    if (-not $sdkVerDir) { throw "Windows 10/11 SDK headers (um\windows.h) not found under $winKitsRoot" }
    $sdkVer = $sdkVerDir.Name

    $incDirs = @(
        (Join-Path $env:LOOPUI_MSVC_ROOT 'include'),
        (Join-Path $winKitsRoot "Include\$sdkVer\ucrt"),
        (Join-Path $winKitsRoot "Include\$sdkVer\shared"),
        (Join-Path $winKitsRoot "Include\$sdkVer\um"),
        (Join-Path $winKitsRoot "Include\$sdkVer\winrt")
    )
    $libDirs = @(
        (Join-Path $env:LOOPUI_MSVC_ROOT 'lib\x64'),
        (Join-Path $winKitsRoot "Lib\$sdkVer\ucrt\x64"),
        (Join-Path $winKitsRoot "Lib\$sdkVer\um\x64")
    )

    $rcFile  = Join-Path $tmpBuildDir 'standalone.rc'
    $resFile = Join-Path $tmpBuildDir 'standalone.res'
    $objFile = Join-Path $tmpBuildDir 'standalone_launcher_win32.obj'

    $verRcTxt = Get-Content (Join-Path $repoRoot 'src\version.rc') -Raw
    $manEsc   = $manifestPath.Replace('\', '/')
    $payEsc   = $payloadPath.Replace('\', '/')
    $rcContent = "1 24 `"$manEsc`"`r`n$verRcTxt`r`n2000 RCDATA `"$payEsc`"`r`n"
    [System.IO.File]::WriteAllText($rcFile, $rcContent, [System.Text.UTF8Encoding]::new($false))

    $rcArgs = @('/nologo', '/C', '65001')
    foreach ($id in $incDirs) { $rcArgs += @('/I', $id) }
    $rcArgs += @('/FO', $resFile, $rcFile)
    & $llvmRcExe @rcArgs
    if ($LASTEXITCODE -ne 0) { throw "llvm-rc failed compiling standalone.rc!" }

    $clArgs = @('/nologo', '/c', '/MT', '/O2', '/Ob3', '/Gw', '/Gy', '/EHs-c-', '/GR-', '/std:c++20', '/utf-8', '/DUNICODE', '/D_UNICODE', '/DNDEBUG', '/W4', '/WX')
    foreach ($id in $incDirs) { $clArgs += "/imsvc$id" }
    $clArgs += @("/Fo$objFile", (Join-Path $repoRoot 'scripts\standalone_launcher_win32.cpp'))
    & $clangClExe @clArgs
    if ($LASTEXITCODE -ne 0) { throw "clang-cl failed compiling standalone_launcher_win32.cpp!" }

    $linkArgs = @('/NOLOGO', '/SUBSYSTEM:WINDOWS', '/MACHINE:X64', '/INCREMENTAL:NO', '/OPT:REF', '/OPT:ICF', '/MANIFEST:NO')
    foreach ($ld in $libDirs) { $linkArgs += "/LIBPATH:$ld" }
    $linkArgs += @($objFile, $resFile, 'kernel32.lib', 'user32.lib', 'shell32.lib', 'cabinet.lib', "/OUT:$standalonePath")
    & $lldLinkExe @linkArgs
    if ($LASTEXITCODE -ne 0) { throw "lld-link failed linking $standalonePath!" }
} finally {
    if (Test-Path $tmpBuildDir) { Remove-Item -Path $tmpBuildDir -Recurse -Force -ErrorAction SilentlyContinue }
}

# Verify Edition 2 imports ZERO dynamic VC CRT DLLs!
$standaloneImports = Get-PeImportedDllNames $standalonePath
Write-Host ("  Verified standalone launcher imports: " + ($standaloneImports -join ', '))
foreach ($imp in $standaloneImports) {
    if ($imp -match '^(vcruntime|msvcp|concrt|vccorlib|ucrtbased|api-ms-win-crt)') {
        throw "Standalone zero-dependency violation: $standalonePath imports dynamic CRT DLL '$imp'!"
    }
}

Write-Host "[5/6] Compressing portable .zip archive (single-file EndfieldTradeHUD.exe + docs & licenses) -> $zipPath ..."
New-Item -ItemType Directory -Path $stageDir -Force | Out-Null
try {
    Copy-Item -Path $nativeExePath -Destination (Join-Path $stageDir 'EndfieldTradeHUD.exe') -Force
    foreach ($doc in @('README.md', 'README.zh-CN.md', 'CHANGELOG.md', 'LICENSE')) {
        $docSrc = Join-Path $repoRoot $doc
        if (-not (Test-Path $docSrc)) { throw "Missing required root doc: $docSrc" }
        Copy-Item -Path $docSrc -Destination (Join-Path $stageDir $doc) -Force
    }
    Copy-Item -Path (Join-Path $FontsSourceDir 'HarmonyOS-Sans-LICENSE.txt') -Destination (Join-Path $stageDir 'HarmonyOS-Sans-LICENSE.txt') -Force
    Copy-Item -Path (Join-Path $FontsSourceDir 'NotoSansSC-OFL.txt') -Destination (Join-Path $stageDir 'NotoSansSC-OFL.txt') -Force

    if (Get-ChildItem -Path $stageDir -Recurse -Filter '*.pdb' -ErrorAction SilentlyContinue) {
        throw "Packaging error: .pdb debug symbols must not be staged in release directory!"
    }
    Compress-Archive -Path (Join-Path $stageDir '*') -DestinationPath $zipPath -CompressionLevel Optimal -Force
} finally {
    if (Test-Path $stageDir) { Remove-Item -Path $stageDir -Recurse -Force -ErrorAction SilentlyContinue }
}

Write-Host "[6/6] Writing dist/SHA256SUMS.txt..."
$nativeItem     = Get-Item $nativeExePath
$standaloneItem = Get-Item $standalonePath
$zipItem        = Get-Item $zipPath

$nativeHash     = (Get-FileHash -Path $nativeExePath  -Algorithm SHA256).Hash.ToLowerInvariant()
$standaloneHash = (Get-FileHash -Path $standalonePath -Algorithm SHA256).Hash.ToLowerInvariant()
$zipHash        = (Get-FileHash -Path $zipPath        -Algorithm SHA256).Hash.ToLowerInvariant()

$shaLines = @(
    "$nativeHash  $($nativeItem.Name)",
    "$standaloneHash  $($standaloneItem.Name)",
    "$zipHash  $($zipItem.Name)"
)
[System.IO.File]::WriteAllLines($shaPath, $shaLines, [System.Text.UTF8Encoding]::new($false))

Write-Host "`n=== ALL 3 RELEASE EDITIONS READY ==="
Write-Host ("1. Native Single-EXE     : {0} ({1:N0} bytes)" -f $nativeItem.FullName, $nativeItem.Length)
Write-Host ("   SHA256                : {0}" -f $nativeHash)
Write-Host ("2. Standalone Single-EXE : {0} ({1:N0} bytes)" -f $standaloneItem.FullName, $standaloneItem.Length)
Write-Host ("   SHA256                : {0}" -f $standaloneHash)
Write-Host ("3. Portable ZIP Archive  : {0} ({1:N0} bytes)" -f $zipItem.FullName, $zipItem.Length)
Write-Host ("   SHA256                : {0}" -f $zipHash)

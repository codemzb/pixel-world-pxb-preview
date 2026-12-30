# package_windows.ps1 - One-shot Windows packaging: assemble the portable dist
# folder and build the Inno Setup 6 installer (+ portable zip).
#
# Single entry point for local AND CI (.github/workflows/ci.yml). Every ISCC
# input is passed as an ABSOLUTE /D define. Version is parsed from
# src/app/i18n.h (kAppVersion); file-association contract values are parsed
# from src/core/pxb_reg_contract.h.
#
# Auto-detects static vs dynamic SDL3 by checking whether pxb-preview.exe
# imports SDL3.dll (static Tier-2 builds omit SDL3.dll). Loose icon.png is not
# shipped on Windows (title bar & native About dialog use embedded icon.ico).
param(
    [string]$AppBuild   = "build",
    [string]$ThumbBuild = "build_thumb",
    [string]$SDL3Dir    = "",
    [string]$MingwBin   = "",
    [string]$Iscc       = "",
    [string]$OutDir     = "dist\windows"
)
$ErrorActionPreference = "Stop"
$root = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path

function Resolve-First {
    param([string[]]$Paths, [string]$What)
    foreach ($p in $Paths) {
        if ($p -and (Test-Path $p)) { return (Resolve-Path $p).Path }
    }
    throw "cannot locate $What; tried: $($Paths -join ', ')"
}

# ---- inputs -------------------------------------------------------------------
$appExe = Resolve-First @((Join-Path $AppBuild "pxb-preview.exe")) `
    "pxb-preview.exe (cmake --build $AppBuild first)"
$thumb = Resolve-First @((Join-Path $ThumbBuild "PxbThumbnailHandler.dll")) `
    "PxbThumbnailHandler.dll (cmake --build $ThumbBuild first)"

# Detect whether pxb-preview.exe imports SDL3.dll (static builds do not).
$exeAscii = [System.Text.Encoding]::ASCII.GetString([System.IO.File]::ReadAllBytes($appExe))
$needsSdl3Dll = $exeAscii.Contains("SDL3.dll`0")
$sdl3dll = $null
if ($needsSdl3Dll) {
    $sdl3Candidates = @()
    if ($SDL3Dir) {
        $sdl3Candidates += (Join-Path $SDL3Dir "bin\SDL3.dll")
        $sdl3Candidates += (Join-Path $SDL3Dir "SDL3.dll")
    }
    $sdl3Candidates += (Join-Path $root "external\SDL3\bin\SDL3.dll")
    $sdl3dll = Resolve-First $sdl3Candidates `
        "SDL3.dll (run scripts/fetch_sdl3.ps1 or pass -SDL3Dir)"
} else {
    Write-Host "SDL3 linked statically; skipping SDL3.dll"
}

# libwinpthread-1.dll is dynamically imported by both exe and thumbnail DLL.
$pthreadCandidates = @()
if ($MingwBin) {
    $pthreadCandidates += (Join-Path $MingwBin "libwinpthread-1.dll")
}
$pthreadCandidates += (Join-Path $root "external\mingw-runtime\libwinpthread-1.dll")
$pthreadCandidates += "C:\msys64\ucrt64\bin\libwinpthread-1.dll"
$pthreadCandidates += "C:\tools\msys64\ucrt64\bin\libwinpthread-1.dll"
$pthreadCandidates += "C:\msys64\mingw64\bin\libwinpthread-1.dll"
$pthreadCandidates += "C:\tools\msys64\mingw64\bin\libwinpthread-1.dll"
if ($env:RUNNER_TEMP) {
    $pthreadCandidates += (Join-Path $env:RUNNER_TEMP "msys64\ucrt64\bin\libwinpthread-1.dll")
    $pthreadCandidates += (Join-Path $env:RUNNER_TEMP "msys64\mingw64\bin\libwinpthread-1.dll")
}
$pthread = Resolve-First $pthreadCandidates `
    "libwinpthread-1.dll (pass -MingwBin pointing at the MinGW toolchain's bin dir)"

$strip = $null
$stripCandidates = @()
if ($MingwBin) { $stripCandidates += (Join-Path $MingwBin "strip.exe") }
$stripCandidates += (Join-Path (Split-Path $pthread -Parent) "strip.exe")
foreach ($c in $stripCandidates) {
    if ($c -and (Test-Path $c)) { $strip = (Resolve-Path $c).Path; break }
}
if (-not $strip) {
    $stripCmd = Get-Command strip -ErrorAction SilentlyContinue
    if ($stripCmd) { $strip = $stripCmd.Source }
}

$isccCandidates = @()
if ($Iscc) { $isccCandidates += $Iscc }
$isccCmd = Get-Command iscc -ErrorAction SilentlyContinue
if ($isccCmd) { $isccCandidates += $isccCmd.Source }
$isccCandidates += (Join-Path $env:LOCALAPPDATA "Programs\Inno Setup 6\ISCC.exe")
$isccCandidates += (Join-Path ${env:ProgramFiles(x86)} "Inno Setup 6\ISCC.exe")
$isccCandidates += (Join-Path $env:ProgramFiles "Inno Setup 6\ISCC.exe")
$isccExe = Resolve-First $isccCandidates "Inno Setup 6 (ISCC.exe)"

# ---- version & contract: single sources of truth --------------------------------
$version = "0.0.0"
$i18n = Get-Content (Join-Path $root "src\app\i18n.h") -Raw
if ($i18n -match 'kAppVersion\s*=\s*"([^"]+)"') { $version = $Matches[1] }

$contract = Get-Content (Join-Path $root "src\core\pxb_reg_contract.h") -Raw
$progId = "PxbPreview.pxbfile"
$clsid = "{A1B2C3D4-0001-4E5F-8A9B-112233445566}"
$shellexKey = "{E357FCCD-A995-4576-B01F-234630154E96}"
if ($contract -match 'PXB_PROGID_W\s+L"([^"]+)"') { $progId = $Matches[1] }
if ($contract -match 'PXB_CLSID_STR_W\s+L"([^"]+)"') { $clsid = $Matches[1] }
if ($contract -match 'PXB_SHELLEX_KEY_W\s+L"([^"]+)"') { $shellexKey = $Matches[1] }
Write-Host "Packaging PXB Preview v$version"

# ---- assemble a clean portable dist folder --------------------------------------
$outBase = Join-Path $root $OutDir
$dist = Join-Path $outBase "pxb-preview-$version-win64"
if (Test-Path $dist) { Remove-Item $dist -Recurse -Force }
New-Item -ItemType Directory -Force -Path $dist | Out-Null

Copy-Item $appExe $dist -Force
Copy-Item $thumb $dist -Force
if ($sdl3dll) { Copy-Item $sdl3dll $dist -Force }
if ($pthread) { Copy-Item $pthread $dist -Force }
Copy-Item (Join-Path $root "README.md") $dist -Force

# Belt-and-braces strip (covers prebuilt SDL3.dll and any unstripped binary).
if ($strip) {
    $toStrip = @("pxb-preview.exe", "PxbThumbnailHandler.dll")
    if ($sdl3dll) { $toStrip += "SDL3.dll" }
    foreach ($f in $toStrip) {
        $p = Join-Path $dist $f
        if (Test-Path $p) {
            & $strip --strip-all $p
            if ($LASTEXITCODE -ne 0) { Write-Warning "strip failed for $f (exit $LASTEXITCODE)" }
        }
    }
}

# ---- Inno Setup 6 installer ------------------------------------------------------
$iss = Join-Path $root "integrations\windows\package.iss"
$setupBase = "pxb-preview-$version-win64-setup"
$setup = Join-Path $outBase "$setupBase.exe"
& $isccExe "/DAppVersion=$version" `
           "/DSourceDir=$dist" `
           "/DAssetsDir=$(Join-Path $root 'assets')" `
           "/DProjectRoot=$root" `
           "/DOutputDir=$outBase" `
           "/DOutputBaseFilename=$setupBase" `
           "/DPxbProgId=$progId" `
           "/DPxbClsid=$clsid" `
           "/DPxbShellexKey=$shellexKey" `
           $iss
if ($LASTEXITCODE -ne 0) { throw "ISCC failed with exit code $LASTEXITCODE" }

# ---- portable zip ----------------------------------------------------------------
$zip = Join-Path $outBase "pxb-preview-$version-win64-portable.zip"
Compress-Archive -Path $dist -DestinationPath $zip -Force

Write-Host ""
Write-Host "Package contents:"
Get-ChildItem $dist -File | Sort-Object Length -Descending | ForEach-Object {
    Write-Host ("  {0,-28} {1,8:N1} KB" -f $_.Name, ($_.Length / 1024.0))
}
Write-Host ""
Write-Host "Done:"
Write-Host ("  dist      : {0}" -f $dist)
Write-Host ("  installer : {0} ({1:N1} KB)" -f $setup, ((Get-Item $setup).Length / 1024.0))
Write-Host ("  portable  : {0} ({1:N1} KB)" -f $zip, ((Get-Item $zip).Length / 1024.0))

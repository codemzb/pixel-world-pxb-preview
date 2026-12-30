# build_sdl3_slim.ps1 - Build a minimal static SDL3 (VIDEO + OpenGL only).
#
# Drops audio/joystick/haptic/hidapi/render/gpu/vulkan/directx/opengles/camera/
# sensor/power/tray/dialog/offscreen/dummy backends so pxb-preview.exe links
# SDL3 statically with zero SDL3.dll (cuts ~5.3 MB raw / ~1.6 MB zipped).
#
# Usage:
#   powershell -ExecutionPolicy Bypass -File scripts\build_sdl3_slim.ps1
# Optional: -Version 3.4.14 -Dest external\SDL3-slim -Force
param(
    [string]$Version = "3.4.14",
    [string]$Dest    = "external\SDL3-slim",
    [switch]$Force
)
$ErrorActionPreference = "Stop"
$ProgressPreference = "SilentlyContinue"

$root = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$destPath = if ([System.IO.Path]::IsPathRooted($Dest)) { $Dest } else { Join-Path $root $Dest }
$cmakeDir = Join-Path $destPath "lib\cmake\SDL3"
$staticLib = Join-Path $destPath "lib\libSDL3.a"

if (-not $Force -and (Test-Path $cmakeDir) -and (Test-Path $staticLib)) {
    Write-Host "Slim static SDL3 $Version already present at $destPath - nothing to do"
    exit 0
}

foreach ($tool in @("cmake", "ninja")) {
    if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) {
        throw "Required tool '$tool' not found on PATH"
    }
}

$name = "SDL3-$Version"
$url = "https://github.com/libsdl-org/SDL/releases/download/release-$Version/$name.zip"
$tmpZip = Join-Path $env:TEMP "$name.zip"
$tmpExtract = Join-Path $env:TEMP "sdl3_slim_src_$Version"
$tmpBuild = Join-Path $env:TEMP "sdl3_slim_build_$Version"

try {
    Write-Host "Downloading $url"
    Invoke-WebRequest -Uri $url -OutFile $tmpZip

    if (Test-Path $tmpExtract) { Remove-Item $tmpExtract -Recurse -Force }
    if (Test-Path $tmpBuild) { Remove-Item $tmpBuild -Recurse -Force }
    Expand-Archive -Path $tmpZip -DestinationPath $tmpExtract -Force

    $srcDir = (Get-ChildItem $tmpExtract -Directory | Select-Object -First 1).FullName
    if (-not $srcDir -or -not (Test-Path (Join-Path $srcDir "CMakeLists.txt"))) {
        throw "Unexpected archive layout in $name.zip"
    }

    # Omit -flto from the cached archive so any GCC minor version can link it.
    $cmakeArgs = @(
        "-S", $srcDir,
        "-B", $tmpBuild,
        "-G", "Ninja",
        "-DCMAKE_BUILD_TYPE=Release",
        "-DCMAKE_C_FLAGS_RELEASE=-Os -DNDEBUG -ffunction-sections -fdata-sections",
        "-DCMAKE_INSTALL_PREFIX=$destPath",
        "-DSDL_SHARED=OFF",
        "-DSDL_STATIC=ON",
        "-DSDL_TEST_LIBRARY=OFF",
        "-DSDL_TESTS=OFF",
        "-DSDL_EXAMPLES=OFF",
        "-DSDL_VIDEO=ON",
        "-DSDL_OPENGL=ON",
        "-DSDL_AUDIO=OFF",
        "-DSDL_RENDER=OFF",
        "-DSDL_GPU=OFF",
        "-DSDL_VULKAN=OFF",
        "-DSDL_DIRECTX=OFF",
        "-DSDL_OPENGLES=OFF",
        "-DSDL_JOYSTICK=OFF",
        "-DSDL_HAPTIC=OFF",
        "-DSDL_HIDAPI=OFF",
        "-DSDL_POWER=OFF",
        "-DSDL_SENSOR=OFF",
        "-DSDL_CAMERA=OFF",
        "-DSDL_TRAY=OFF",
        "-DSDL_DIALOG=OFF",
        "-DSDL_OFFSCREEN=OFF",
        "-DSDL_DUMMYVIDEO=OFF",
        "-DSDL_DUMMYAUDIO=OFF",
        "-DSDL_DISKAUDIO=OFF"
    )

    Write-Host "Configuring slim static SDL3 $Version..."
    & cmake @cmakeArgs
    if ($LASTEXITCODE -ne 0) { throw "SDL3 configure failed with exit code $LASTEXITCODE" }

    Write-Host "Building slim static SDL3 $Version..."
    & cmake --build $tmpBuild --parallel
    if ($LASTEXITCODE -ne 0) { throw "SDL3 build failed with exit code $LASTEXITCODE" }

    if ($Force -and (Test-Path $destPath)) { Remove-Item $destPath -Recurse -Force }
    Write-Host "Installing slim static SDL3 to $destPath..."
    & cmake --install $tmpBuild
    if ($LASTEXITCODE -ne 0) { throw "SDL3 install failed with exit code $LASTEXITCODE" }
}
finally {
    Remove-Item $tmpZip -Force -ErrorAction SilentlyContinue
    Remove-Item $tmpExtract -Recurse -Force -ErrorAction SilentlyContinue
    Remove-Item $tmpBuild -Recurse -Force -ErrorAction SilentlyContinue
}

if (-not (Test-Path $cmakeDir) -or -not (Test-Path $staticLib)) {
    throw "Install incomplete: missing lib/cmake/SDL3 or lib/libSDL3.a in $destPath"
}

$libKB = [math]::Round((Get-Item $staticLib).Length / 1024.0, 1)
Write-Host "Slim static SDL3 $Version ready: $destPath (libSDL3.a: $libKB KB)"
Write-Host "Configure app with: cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=`"$destPath`""

param(
    [string]$Port = "",
    [switch]$Monitor,
    [string]$IdfPath = $env:IDF_PATH,
    [string]$TKeyboardDeps = $env:TKEYBOARD_DEPS_DIR,
    [string]$PeerDeps = $env:LIVE_PEER_DEPS_DIR,
    [string]$PrivateDir = $env:LIVE_VOICE_PRIVATE_DIR
)

$ErrorActionPreference = "Stop"
$Example = $PSScriptRoot
$Repo = (Resolve-Path (Join-Path $Example "..\..")).Path

if (-not $IdfPath) {
    throw "Set IDF_PATH or pass -IdfPath to an ESP-IDF 5.5.x checkout."
}
if (-not $TKeyboardDeps) {
    throw "Set TKEYBOARD_DEPS_DIR or pass -TKeyboardDeps to the external board dependency cache."
}
if (-not $PeerDeps) {
    throw "Set LIVE_PEER_DEPS_DIR or pass -PeerDeps to an external peer cache."
}
if (-not $PrivateDir) {
    throw "Set LIVE_VOICE_PRIVATE_DIR or pass -PrivateDir to the generated private directory."
}

if (-not (Test-Path (Join-Path $IdfPath "export.ps1"))) {
    throw "ESP-IDF export.ps1 was not found at $IdfPath"
}

Set-Location $Repo
. (Join-Path $IdfPath "export.ps1")
$env:IDF_PATH = $IdfPath
$env:TKEYBOARD_DEPS_DIR = (Resolve-Path $TKeyboardDeps).Path
$env:LIVE_PEER_DEPS_DIR = (Resolve-Path $PeerDeps).Path
$env:LIVE_VOICE_PRIVATE_DIR = (Resolve-Path $PrivateDir).Path

$SctpHeader = Join-Path $env:LIVE_PEER_DEPS_DIR "usrsctp\usrsctplib\usrsctp.h"
$MbedTlsCmake = Join-Path $env:LIVE_PEER_DEPS_DIR "mbedtls\CMakeLists.txt"
if (-not (Test-Path $SctpHeader) -or -not (Test-Path $MbedTlsCmake)) {
    Write-Host "Preparing pinned WebRTC dependencies..."
    & python tools\prepare_peer.py $env:LIVE_PEER_DEPS_DIR
    if ($LASTEXITCODE -ne 0) {
        throw "Peer dependency preparation failed with exit code $LASTEXITCODE"
    }
}

$BuildDir = Join-Path $Example "build"
$CacheFile = Join-Path $BuildDir "CMakeCache.txt"
if ((Test-Path $BuildDir) -and -not (Test-Path $CacheFile)) {
    Remove-Item -Recurse -Force $BuildDir
}

& idf.py -C $Example set-target esp32s3
if ($LASTEXITCODE -ne 0) {
    throw "ESP-IDF set-target failed with exit code $LASTEXITCODE"
}
& idf.py -C $Example build
if ($LASTEXITCODE -ne 0) {
    throw "ESP-IDF build failed with exit code $LASTEXITCODE"
}

if ($Port) {
    & idf.py -C $Example -p $Port flash
    if ($LASTEXITCODE -ne 0) {
        throw "Flash failed with exit code $LASTEXITCODE"
    }
    if ($Monitor) {
        & idf.py -C $Example -p $Port monitor
        if ($LASTEXITCODE -ne 0) {
            throw "Monitor failed with exit code $LASTEXITCODE"
        }
    }
} else {
    Write-Host "Build completed. Flash with:"
    Write-Host "idf.py -C `"$Example`" -p COM5 flash monitor"
}

# Downloads the two libraries the port is built with into reference\ (not in git):
#   AMD's address library (MIT), from decaf-emu's copy, and SDL2 (zlib licence).
$ErrorActionPreference = 'Stop'
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
$reference = Join-Path $PSScriptRoot 'reference'
New-Item -ItemType Directory -Force $reference | Out-Null

$addrlib = Join-Path $reference 'addrlib'
if (-not (Test-Path "$addrlib\src\addrinterface.cpp")) {
    git init --quiet $addrlib
    git -C $addrlib fetch --quiet --depth 1 https://github.com/decaf-emu/addrlib.git 194162c47469ce620dd2470eb767ff5e42f5954a
    git -C $addrlib -c advice.detachedHead=false checkout --quiet FETCH_HEAD
    if ($LASTEXITCODE) { throw 'The address library could not be downloaded.' }
}

$sdl = Join-Path $reference 'SDL2'
if (-not (Test-Path "$sdl\SDL2-2.32.10\cmake")) {
    New-Item -ItemType Directory -Force $sdl | Out-Null
    $zip = Join-Path $sdl 'SDL2.zip'
    $ProgressPreference = 'SilentlyContinue'
    Invoke-WebRequest -UseBasicParsing https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/SDL2-devel-2.32.10-VC.zip -OutFile $zip
    Expand-Archive $zip $sdl -Force
    Remove-Item $zip
}
Write-Host 'The libraries are in place.'

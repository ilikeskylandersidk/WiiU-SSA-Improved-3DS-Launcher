# Gets what the Steam Deck version is built with, once: tools for MSYS2, Debian's Linux libraries, SDL3 and the Vulkan
# headers. Everything but the MSYS2 tools goes into steam-deck\linux.
#   setup.ps1 [-Msys2 C:\msys64]
param([string]$Msys2 = 'C:\msys64')
$ErrorActionPreference = 'Stop'
$bash = Join-Path $Msys2 'usr\bin\bash.exe'
if (-not (Test-Path $bash)) { throw "MSYS2 is not in $Msys2. Install it from https://www.msys2.org or name its folder with -Msys2." }
$linux = Join-Path $PSScriptRoot 'linux'
$env:MSYSTEM = 'CLANG64'; $env:CHERE_INVOKING = '1'; $env:MSYS2_ROOT = $Msys2

& $bash -lc 'pacman -S --needed --noconfirm mingw-w64-clang-x86_64-{clang,lld,llvm-tools,cmake,ninja,pkgconf}'
if ($LASTEXITCODE) { throw 'The MSYS2 tools could not be installed.' }

if (-not (Test-Path "$linux\sysroot\usr\include\vulkan\vulkan.h")) {
    py -I "$PSScriptRoot\linux-sysroot.py"
    if ($LASTEXITCODE) { throw 'The Linux libraries could not be downloaded.' }
}
if (-not (Test-Path "$linux\vulkan-headers\vulkan\vulkan.h")) {
    git clone --quiet --depth 1 --branch v1.4.363 https://github.com/KhronosGroup/Vulkan-Headers.git "$linux\src\vulkan-headers"
    if ($LASTEXITCODE) { throw 'The Vulkan headers could not be downloaded.' }
    Copy-Item -Recurse "$linux\src\vulkan-headers\include" "$linux\vulkan-headers"
}
if (-not (Test-Path "$linux\src\SDL\CMakeLists.txt")) {
    git clone --quiet --depth 1 --branch release-3.4.22 https://github.com/libsdl-org/SDL.git "$linux\src\SDL"
    if ($LASTEXITCODE) { throw 'SDL could not be downloaded.' }
}
if (-not (Test-Path "$linux\sdl\lib\libSDL3.so.0")) {
    Push-Location $PSScriptRoot
    & $bash -lc 'bash ./linux-sdl.sh'
    $failed = $LASTEXITCODE
    Pop-Location
    if ($failed) { throw 'SDL could not be built.' }
}
Write-Host 'Everything for the Steam Deck build is in place.'

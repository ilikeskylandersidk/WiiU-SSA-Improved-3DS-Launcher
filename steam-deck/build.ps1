# Builds the Steam Deck (Linux) programs on Windows. Run setup.ps1 first.
#   build.ps1 launcher
#   build.ps1 spyro                                 first spyro-wiiu\runtime\build.cmd, which translates the game
#   build.ps1 3ds -Recomp C:\3dsrecomp -Games sf,tt  first the Windows build of the same games
param(
    [Parameter(Mandatory)][ValidateSet('launcher', 'spyro', '3ds')][string]$What,
    [string]$Recomp,
    [ValidateSet('ssa', 'giants', 'sf', 'tt', 'scr')][string[]]$Games = @('ssa', 'giants', 'sf', 'tt', 'scr'),
    [string]$Msys2 = 'C:\msys64'
)
$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot -replace '\\', '/'
$root = (Split-Path $PSScriptRoot) -replace '\\', '/'
$env:MSYS2_ROOT = $Msys2
$env:PATH = "$Msys2\clang64\bin;$env:PATH"
if (-not (Test-Path "$here/linux/sdl/lib/libSDL3.so.0")) { throw 'Run setup.ps1 first.' }

function Build-Linux([string]$Source, [string]$Output, [string[]]$Options) {
    cmake -S $Source -B $Output -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_TOOLCHAIN_FILE=$here/linux.cmake" @Options
    if ($LASTEXITCODE) { throw "$Source could not be set up for the build." }
    cmake --build $Output
    if ($LASTEXITCODE) { throw "$Source did not build." }
}

if ($What -eq 'launcher') {
    Build-Linux $root "$here/build/launcher" @('-DBUILD_TESTING=OFF')
} elseif ($What -eq 'spyro') {
    $generated = "$root/spyro-wiiu/build/spyro_gen"
    if (-not (Test-Path "$generated/sources.cmake")) { throw 'Build the Windows version first: spyro-wiiu\README.md.' }
    Build-Linux "$root/spyro-wiiu/runtime" "$here/build/spyro" @("-DVulkan_INCLUDE_DIR=$here/linux/vulkan-headers", "-DGEN_DIR=$generated")
} else {
    if (-not $Recomp) { throw 'Name the 3dsrecomp folder with -Recomp.' }
    $source = (Resolve-Path $Recomp).Path -replace '\\', '/'
    foreach ($game in $Games) {
        if (-not (Test-Path "$source/generated/$game/table.c")) { throw "Build the Windows version of '$game' first: 3ds\README.md." }
        Build-Linux $source "$here/build/$game" @("-DGAME=$game")
    }
}

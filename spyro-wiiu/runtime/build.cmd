@echo off
rem Builds the runtime. Needs the Vulkan SDK and reference\addrlib (see
rem README.md). Run tools\recomp\build.cmd first (it provides
rem the translator and zlib). Output: build\runtime\"Skylanders Spyro's Adventure.exe"
setlocal
set "ROOT=%~dp0.."
set "RPX=%ROOT%\game\extracted\0005000010142d00_v0\code\tfbGame_cafe.rpx"
rem The translation mod's code changes are translated into the game, so the mod
rem must be installed first (languages.cmd). Only what changed is rewritten.
set "MOD=%ROOT%\mods\ssa-translation"
if not exist "%MOD%\patches.txt" (
  echo The translation mod is not installed: run languages.cmd first.
  exit /b 1
)
py -P -E "%ROOT%\tools\mod\patches.py" "%MOD%\patches.txt" "%ROOT%\build\ssa_patches.txt" || exit /b 1
"%ROOT%\build\recomp\cafe-recomp.exe" "%RPX%" "%ROOT%\build\spyro_gen" --patches "%ROOT%\build\ssa_patches.txt" || exit /b 1
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" || exit /b 1
set "LLVM=%VCINSTALLDIR%Tools\Llvm\x64\bin"
if not defined VULKAN_SDK set "VULKAN_SDK=C:\VulkanSDK\1.4.363.0"
cmake -S "%~dp0." -B "%ROOT%\build\runtime" -G Ninja -DCMAKE_BUILD_TYPE=Release ^
  "-DCMAKE_CXX_COMPILER=%LLVM:\=/%/clang++.exe" ^
  "-DCMAKE_TOOLCHAIN_FILE=%VCPKG_ROOT:\=/%/scripts/buildsystems/vcpkg.cmake" ^
  -DVCPKG_TARGET_TRIPLET=x64-windows -DVCPKG_MANIFEST_MODE=OFF ^
  "-DVCPKG_INSTALLED_DIR=%ROOT:\=/%/build/recomp/vcpkg_installed" ^
  "-DGEN_DIR=%ROOT:\=/%/build/spyro_gen" || exit /b 1
cmake --build "%ROOT%\build\runtime"

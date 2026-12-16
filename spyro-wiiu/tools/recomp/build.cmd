@echo off
rem Builds the recompiler with Clang + Ninja. Output: build\recomp
setlocal
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" || exit /b 1
set "LLVM=%VCINSTALLDIR%Tools\Llvm\x64\bin"
cmake -S "%~dp0." -B "%~dp0..\..\build\recomp" -G Ninja -DCMAKE_BUILD_TYPE=Release ^
  "-DCMAKE_CXX_COMPILER=%LLVM:\=/%/clang++.exe" ^
  "-DCMAKE_TOOLCHAIN_FILE=%VCPKG_ROOT:\=/%/scripts/buildsystems/vcpkg.cmake" ^
  -DVCPKG_TARGET_TRIPLET=x64-windows || exit /b 1
cmake --build "%~dp0..\..\build\recomp"

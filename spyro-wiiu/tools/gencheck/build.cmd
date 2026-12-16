@echo off
rem Compiles the generated code in build\spyro_gen. Output: build\gencheck
setlocal
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" || exit /b 1
set "LLVM=%VCINSTALLDIR%Tools\Llvm\x64\bin"
cmake -S "%~dp0." -B "%~dp0..\..\build\gencheck" -G Ninja -DCMAKE_BUILD_TYPE=Release ^
  "-DCMAKE_CXX_COMPILER=%LLVM:\=/%/clang++.exe" ^
  "-DGEN_DIR=%~dp0..\..\build\spyro_gen" || exit /b 1
cmake --build "%~dp0..\..\build\gencheck" -- -k 0

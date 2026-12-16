@echo off
rem Testing only: starts the game as if no effect had ever been prepared, to
rem see how new effects look. The saved pipelines are set aside, not deleted.
if exist "%~dp0..\build\cache\pipelines.bin" move /y "%~dp0..\build\cache\pipelines.bin" "%~dp0..\build\cache\pipelines.bin.bak" >nul
set "__GL_SHADER_DISK_CACHE_PATH=%~dp0..\build\fresh-driver-cache\%RANDOM%%RANDOM%"
mkdir "%__GL_SHADER_DISK_CACHE_PATH%"
call "%~dp0run.cmd"

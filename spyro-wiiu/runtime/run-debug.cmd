@echo off
rem Starts the game with its built-in developer mode. Saves and figures are
rem separate copies (build\save_debug and figures_debug), so normal progress is
rem not touched. "run-debug.cmd qa" picks another configuration.
setlocal
if "%~1"=="" (set "SSAPORT_DEBUG_MENU=development") else (set "SSAPORT_DEBUG_MENU=%~1")
call "%~dp0run.cmd"

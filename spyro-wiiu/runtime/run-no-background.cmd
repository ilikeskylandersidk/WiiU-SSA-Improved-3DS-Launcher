@echo off
rem Starts the game with background preparation of new effects turned off (as
rem before: a short pause instead of an effect appearing a moment late).
set SSAPORT_ASYNC_PIPELINES=0
call "%~dp0run.cmd"

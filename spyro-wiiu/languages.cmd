@echo off
rem A tick box per language for the translation mod. English is always installed.
py -P -E "%~dp0tools\mod\languages.py" %*
if errorlevel 1 pause

@echo off
set /p "EXTS=Enter extensions (e.g. .pch .obj), or press Enter for all: "
"%~dp0read_files.exe" %1 %EXTS%
pause

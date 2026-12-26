@echo off
setlocal EnableExtensions

set "APP_SOURCE=code\main.cpp"
set "APP_OUTPUT=framework.exe"
set "APP_BUILD_DIR=.\BUILD.out"

call "code\big-dog-fw\build.bat" %*
exit /b %ERRORLEVEL%

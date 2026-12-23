@echo off

set BUILD_DIR=.\BUILD.out
set EXEC_NAME=framework.exe

pushd %BUILD_DIR%
.\%EXEC_NAME%
popd

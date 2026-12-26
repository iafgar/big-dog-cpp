@echo off
setlocal EnableExtensions

rem Framework-owned build script.
rem Caller (app build.bat) sets:
rem   APP_SOURCE    source file path (relative to caller cwd or absolute)
rem   APP_OUTPUT    executable name inside APP_BUILD_DIR
rem   APP_BUILD_DIR output directory (default .\BUILD.out)
rem Arguments: run, /silent, /no-time, /no-cls

set "FW_DIR=%~dp0"
if not defined APP_BUILD_DIR set "APP_BUILD_DIR=.\BUILD.out"
if not defined APP_OUTPUT set "APP_OUTPUT=framework.exe"

set "RUN_BUILD=no"
set "SHOW_BUILD_TIME=yes"
set "DO_CLS=yes"

:parse_args
if "%~1"=="" goto :args_done
if /I "%~1"=="run"      set RUN_BUILD=yes
if /I "%~1"=="/silent"  set SHOW_BUILD_TIME=no
if /I "%~1"=="/no-time" set SHOW_BUILD_TIME=no
if /I "%~1"=="/no-cls"  set DO_CLS=no
shift
goto :parse_args
:args_done

if /I "%DO_CLS%"=="yes" cls

rem Locate the MSVC toolchain when this isn't a Developer Command Prompt.
where cl >nul 2>&1
if not errorlevel 1 goto :have_cl

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto :no_cl

set "VSDIR="
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"

if not defined VSDIR goto :no_cl
if not exist "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" goto :no_cl

call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul
goto :have_cl

:no_cl
echo Could not find cl.exe nor vcvars64.bat.
echo Install the "Desktop development with C++" workload of Visual Studio.
exit /b 1

:have_cl

if not defined APP_SOURCE set "APP_SOURCE=..\code\main.cpp"
for %%I in ("%APP_SOURCE%") do set "APP_SOURCE_ABS=%%~fI"

rem /nologo don't display stuff when invoking `cl`.
rem /Fe:<path> specifies the path of the executable.
rem /EHsc enable exception handling (required by the toolchain).
rem /Zi debug info, /Od disable optimizations, /INCREMENTAL:no no incremental link.
rem /FC full paths in diagnostics.
rem /utf-8 keep non-ascii comments/strings.
rem /W4 maximum warning level.
rem /wd4505 unreferenced static function (single-TU utility headers).
rem /wd4456 shadowing: the DeferLoop macro intentionally nests.
rem Link libraries are declared with #pragma comment(lib, ...) in the headers
rem that use them, so adding a framework dependency does not touch this script.

set "COMPILER_FLAGS=/nologo /EHsc /std:c++17 /W4 /wd4505 /wd4456 /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS /I"%FW_DIR%deps\freetype\include" /utf-8 /FC /Zi /Od /INCREMENTAL:no"

IF NOT EXIST "%APP_BUILD_DIR%" mkdir "%APP_BUILD_DIR%"
pushd "%APP_BUILD_DIR%"

if /I "%SHOW_BUILD_TIME%"=="yes" call :TimeMark BUILD_T0

cl %COMPILER_FLAGS% "%APP_SOURCE_ABS%" /Fo:.\ /Fe:%APP_OUTPUT%
set "BUILD_EXIT=%ERRORLEVEL%"

if /I "%SHOW_BUILD_TIME%"=="yes" (
    call :TimeMark BUILD_T1
    call :TimeElapsed BUILD_T0 BUILD_T1
)

if %BUILD_EXIT% neq 0 (
    echo build failed... exiting
    popd
    exit /b %BUILD_EXIT%
)

if /I "%RUN_BUILD%"=="yes" (
    %APP_OUTPUT%
)

popd

goto :eof

rem --- build timer (centisecond resolution, pure batch) -----------------------

:TimeMark
for /f "tokens=1-4 delims=:,. " %%a in ("%TIME%") do call :TimeMarkTokens %%a %%b %%c %%d
set "%~1=%_cs%"
goto :eof

:TimeMarkTokens
set "TH=0%1"
set "TM=0%2"
set "TS=0%3"
set "TC=0%4"
if "%4"=="" set "TC=00"
set /a _cs=((1%TH:~-2%-100)*3600+(1%TM:~-2%-100)*60+(1%TS:~-2%-100))*100+(1%TC:~-2%-100)
goto :eof

:TimeElapsed
set /a _el=%~2-%~1
if %_el% lss 0 set /a _el+=8640000
set /a _el_s=_el/100
set /a _el_cs=_el%%100
if %_el_cs% lss 10 (
    echo build time: %_el_s%.0%_el_cs% s
) else (
    echo build time: %_el_s%.%_el_cs% s
)
goto :eof

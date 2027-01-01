@echo off
setlocal EnableExtensions

rem Framework-owned build script.
rem Caller (app build.bat) sets:
rem   APP_SOURCE    source file path (relative to caller cwd or absolute)
rem   APP_OUTPUT    executable name inside APP_BUILD_DIR
rem   APP_BUILD_DIR output directory (default .\BUILD.out)
rem   APP_FREETYPE  "no" skips compiling the FreeType translation unit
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

rem Fast path: resolve the latest VS toolset and Windows SDK folders and set
rem PATH/INCLUDE/LIB directly. vcvars64.bat takes ~3 s on every invocation;
rem this takes ~0.1 s. Falls back to vcvars64.bat if anything is missing.
call :setup_msvc_env
if not errorlevel 1 goto :have_cl

call :setup_vcvars64
if errorlevel 1 goto :no_cl
goto :have_cl

:no_cl
echo Could not find cl.exe nor vcvars64.bat.
echo Install the "Desktop development with C++" workload of Visual Studio.
exit /b 1

:have_cl

if not defined APP_SOURCE set "APP_SOURCE=..\code\main.cpp"
for %%I in ("%APP_SOURCE%") do set "APP_SOURCE_ABS=%%~fI"

rem FreeType is compiled as its own C translation unit in the same cl call.
rem /MP builds it in parallel with the app TU; APP_FREETYPE=no skips it for
rem sources that do not use font.h.
set "FREETYPE_SOURCE="
if /I not "%APP_FREETYPE%"=="no" set "FREETYPE_SOURCE=%FW_DIR%deps\freetype\ft2_single.c"

rem /nologo don't display stuff when invoking `cl`.
rem /Fe:<path> specifies the path of the executable.
rem /EHsc enable exception handling (required by the toolchain).
rem /Zi debug info, /Od disable optimizations, /INCREMENTAL:no no incremental link.
rem /MP compile multiple source files in parallel; /FS serializes PDB writes
rem from those compiler processes.
rem /FC full paths in diagnostics.
rem /utf-8 keep non-ascii comments/strings.
rem /W4 maximum warning level.
rem /wd4505 unreferenced static function (single-TU utility headers).
rem /wd4456 shadowing: the DeferLoop macro intentionally nests.
rem Link libraries are declared with #pragma comment(lib, ...) in the headers
rem that use them, so adding a framework dependency does not touch this script.

set "COMPILER_FLAGS=/nologo /EHsc /std:c++17 /W4 /wd4505 /wd4456 /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS /I"%FW_DIR%deps\freetype\include" /utf-8 /FC /Zi /Od /INCREMENTAL:no /MP /FS"

IF NOT EXIST "%APP_BUILD_DIR%" mkdir "%APP_BUILD_DIR%"
pushd "%APP_BUILD_DIR%"

if /I "%SHOW_BUILD_TIME%"=="yes" call :TimeMark BUILD_T0

if not defined FREETYPE_SOURCE goto :compile_app_only
cl %COMPILER_FLAGS% "%APP_SOURCE_ABS%" "%FREETYPE_SOURCE%" /Fo:.\ /Fe:%APP_OUTPUT%
goto :compile_done

:compile_app_only
cl %COMPILER_FLAGS% "%APP_SOURCE_ABS%" /Fo:.\ /Fe:%APP_OUTPUT%

:compile_done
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

rem --- toolchain discovery (no vcvars) ---------------------------------------

:setup_msvc_env
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" exit /b 1

set "VSDIR="
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR exit /b 1

set "MSVC_DIR="
for /f "delims=" %%d in ('dir /b /ad /o-n "%VSDIR%\VC\Tools\MSVC" 2^>nul') do call :pick_msvc_dir "%VSDIR%\VC\Tools\MSVC\%%d"
if not defined MSVC_DIR exit /b 1

set "SDKDIR="
if exist "%ProgramFiles(x86)%\Windows Kits\10\Include" set "SDKDIR=%ProgramFiles(x86)%\Windows Kits\10"
if not defined SDKDIR if exist "%ProgramFiles%\Windows Kits\10\Include" set "SDKDIR=%ProgramFiles%\Windows Kits\10"
if not defined SDKDIR exit /b 1

set "SDKVER="
for /f "delims=" %%d in ('dir /b /ad /o-n "%SDKDIR%\Include" 2^>nul') do call :pick_sdk_version "%%d"
if not defined SDKVER exit /b 1

set "PATH=%MSVC_DIR%\bin\HostX64\x64;%PATH%"
if exist "%SDKDIR%\bin\%SDKVER%\x64" set "PATH=%SDKDIR%\bin\%SDKVER%\x64;%PATH%"

set "INCLUDE=%MSVC_DIR%\include;%SDKDIR%\Include\%SDKVER%\ucrt;%SDKDIR%\Include\%SDKVER%\shared;%SDKDIR%\Include\%SDKVER%\um"
if exist "%SDKDIR%\Include\%SDKVER%\winrt" set "INCLUDE=%INCLUDE%;%SDKDIR%\Include\%SDKVER%\winrt"
if exist "%SDKDIR%\Include\%SDKVER%\cppwinrt" set "INCLUDE=%INCLUDE%;%SDKDIR%\Include\%SDKVER%\cppwinrt"

set "LIB=%MSVC_DIR%\lib\x64;%SDKDIR%\Lib\%SDKVER%\ucrt\x64;%SDKDIR%\Lib\%SDKVER%\um\x64"
set "LIBPATH=%LIB%"

set "VCToolsInstallDir=%MSVC_DIR%\"
set "WindowsSdkDir=%SDKDIR%\"
set "WindowsSDKVersion=%SDKVER%\"
set "UCRTVersion=%SDKVER%"
set "Platform=x64"
exit /b 0

:pick_msvc_dir
if defined MSVC_DIR exit /b 0
if exist "%~1\bin\HostX64\x64\cl.exe" set "MSVC_DIR=%~1"
exit /b 0

:pick_sdk_version
if defined SDKVER exit /b 0
if not exist "%SDKDIR%\Include\%~1\ucrt\stdio.h" exit /b 0
if not exist "%SDKDIR%\Include\%~1\um\Windows.h" exit /b 0
set "SDKVER=%~1"
exit /b 0

:setup_vcvars64
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" exit /b 1

set "VSDIR="
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR exit /b 1
if not exist "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" exit /b 1

call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul
exit /b 0

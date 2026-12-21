@echo off

cls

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

set CODE=..\code
set BUILD_DIR=.\BUILD.out
set OUT_PATH=.\game.exe

rem /nologo don't display stuff when invoking `cl`.
rem /Fe:<path> specifies the path of the executable.
rem /E turn on exception handling.
rem /H some c++ exception nonsense.
rem /s more c++ exception nonsense.
rem /c avoiding c++ exception nonsense in extern "c" functions.
rem /Zi debug info.
rem /Od disable optimizations.
rem /INCREMENTAL:no incremantal nonsense fuck off.
rem /FC full paths in diagnostics.
rem /utf-8 keep non-ascii comments/strings (we write comments in spanish).
rem /W4 maximum warning level.
rem /wd4505 unreferenced static function (single-TU utility headers).
rem /wd4456 shadowing: the DeferLoop macro intentionally nests.

set COMPILER_MACROS=/DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS
set COMPILER_FLAGS=/EHsc /nologo /std:c++17 /W4 /wd4505 /wd4456 %COMPILER_MACROS% /utf-8 /FC /Zi /Od /INCREMENTAL:no %CODE%\main.cpp /Fe:%OUT_PATH% 
set LINKER_FLAGS=user32.lib d3d11.lib dxgi.lib d3dcompiler.lib dxguid.lib

set RUN_BUILD=no

if /I "%~1"=="run" (
    set RUN_BUILD=yes
)

IF NOT EXIST %BUILD_DIR% mkdir %BUILD_DIR%
pushd %BUILD_DIR%

cl %COMPILER_FLAGS% /link %LINKER_FLAGS%

if %ERRORLEVEL% neq 0 (
    echo build failed... exiting
    popd
    exit /b %ERRORLEVEL%
)

if /I "%RUN_BUILD%"=="yes" (
    %OUT_PATH%
)

popd

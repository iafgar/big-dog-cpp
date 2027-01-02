@echo off
rem Opt-in GPU smoke test: builds framework.exe + png_diff_test.exe, runs the
rem 3D tab headless with WARP for a fixed number of deterministic frames and
rem validates exit code, screenshot, log and probe. Optional golden diff runs
rem only when tests\golden\tab3d_1280x720.png exists; pass /update-golden (or
rem --update-golden) to copy the current capture there.
setlocal EnableExtensions

set "APP_DIR=%~dp0"
pushd "%APP_DIR%" || exit /b 1

set "APP_BUILD_DIR=.\BUILD.out"
set "ART_DIR=%CD%\BUILD.out\gpu_artifacts"
set "EXE=%CD%\BUILD.out\framework.exe"
set "DIFF_EXE=%CD%\BUILD.out\png_diff_test.exe"
set "SHOT=%ART_DIR%\tab3d_1280x720.png"
set "LOG=%ART_DIR%\tab3d.log"
set "GOLDEN=%CD%\tests\golden\tab3d_1280x720.png"

echo [test_gpu] building framework.exe...
set "APP_SOURCE=code\main.cpp"
set "APP_OUTPUT=framework.exe"
call "code\big-dog-fw\build.bat" /silent /no-cls
if errorlevel 1 goto :build_failed

echo [test_gpu] building png_diff_test.exe...
set "APP_SOURCE=tests\png_diff_test.cpp"
set "APP_OUTPUT=png_diff_test.exe"
set "APP_FREETYPE=no"
call "code\big-dog-fw\build.bat" /silent /no-cls
if errorlevel 1 goto :build_failed
set "APP_FREETYPE="

if not exist "%ART_DIR%" mkdir "%ART_DIR%"
if exist "%SHOT%" del /q "%SHOT%"
if exist "%LOG%" del /q "%LOG%"

echo [test_gpu] running headless 3D capture (WARP, 1280x720, 30 frames)...
start "" /wait "%EXE%" --headless --tab 3d --frames 30 --fixed-dt 0.016666667 --msaa 1 --size 1280x720 --d3d-driver warp --audio 0 --screenshot "%SHOT%" --log-file "%LOG%" --probe 10,10,#F8F9FB,2
set "RC=%ERRORLEVEL%"
if not "%RC%"=="0" (
    echo [test_gpu] framework exited with code %RC%
    goto :fail
)

if not exist "%SHOT%" (
    echo [test_gpu] missing screenshot: "%SHOT%"
    goto :fail
)
if not exist "%LOG%" (
    echo [test_gpu] missing log: "%LOG%"
    goto :fail
)

findstr /C:"[startup] d3d driver=WARP" "%LOG%" >nul
if errorlevel 1 (
    echo [test_gpu] log does not report WARP driver
    goto :fail
)
findstr /C:"[capture] wrote" "%LOG%" >nul
if errorlevel 1 (
    echo [test_gpu] log missing capture entry
    goto :fail
)
findstr /C:"[probe] 10,10" "%LOG%" >nul
if errorlevel 1 (
    echo [test_gpu] log missing probe entry
    goto :fail
)
findstr /C:" PASS" "%LOG%" >nul
if errorlevel 1 (
    echo [test_gpu] probe did not pass
    goto :fail
)

if /I "%~1"=="/update-golden" goto :update_golden
if /I "%~1"=="--update-golden" goto :update_golden
goto :compare_golden

:update_golden
if not exist "%CD%\tests\golden" mkdir "%CD%\tests\golden"
copy /Y "%SHOT%" "%GOLDEN%" >nul
if errorlevel 1 goto :golden_update_failed
echo [test_gpu] updated golden: "%GOLDEN%"

:compare_golden
if not exist "%GOLDEN%" (
    echo [test_gpu] no golden image, skipping diff
    goto :pass
)
"%DIFF_EXE%" "%GOLDEN%" "%SHOT%" --tol 2 --max-bad-pixels 0
if errorlevel 1 goto :golden_failed
goto :pass

:pass
echo [test_gpu] PASS screenshot="%SHOT%" log="%LOG%"
popd
exit /b 0

:build_failed
echo [test_gpu] FAIL build failed
popd
exit /b 1

:golden_update_failed
echo [test_gpu] FAIL could not update golden
goto :fail

:golden_failed
echo [test_gpu] FAIL golden diff
goto :fail

:fail
popd
exit /b 1

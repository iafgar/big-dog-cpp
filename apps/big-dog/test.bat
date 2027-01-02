@echo off
setlocal EnableExtensions

set "APP_BUILD_DIR=.\BUILD.out"

set "APP_SOURCE=tests\base_test.cpp"
set "APP_OUTPUT=base_test.exe"
call "code\big-dog-fw\build.bat" /silent /no-cls
if errorlevel 1 exit /b %ERRORLEVEL%

set "APP_SOURCE=tests\json_test.cpp"
set "APP_OUTPUT=json_test.exe"
set "APP_FREETYPE=no"
call "code\big-dog-fw\build.bat" /silent /no-cls
if errorlevel 1 exit /b %ERRORLEVEL%
set "APP_FREETYPE="

set "APP_SOURCE=tests\audio_test.cpp"
set "APP_OUTPUT=audio_test.exe"
call "code\big-dog-fw\build.bat" /silent /no-cls
if errorlevel 1 exit /b %ERRORLEVEL%

set "APP_SOURCE=tests\font_test.cpp"
set "APP_OUTPUT=font_test.exe"
call "code\big-dog-fw\build.bat" /silent /no-cls
if errorlevel 1 exit /b %ERRORLEVEL%

set "APP_SOURCE=tests\render3d_test.cpp"
set "APP_OUTPUT=render3d_test.exe"
call "code\big-dog-fw\build.bat" /silent /no-cls
if errorlevel 1 exit /b %ERRORLEVEL%

set "APP_SOURCE=tests\scene3d_test.cpp"
set "APP_OUTPUT=scene3d_test.exe"
call "code\big-dog-fw\build.bat" /silent /no-cls
if errorlevel 1 exit /b %ERRORLEVEL%

set "APP_SOURCE=tests\noise_test.cpp"
set "APP_OUTPUT=noise_test.exe"
call "code\big-dog-fw\build.bat" /silent /no-cls
if errorlevel 1 exit /b %ERRORLEVEL%

set "APP_SOURCE=tests\gltf_test.cpp"
set "APP_OUTPUT=gltf_test.exe"
call "code\big-dog-fw\build.bat" /silent /no-cls
if errorlevel 1 exit /b %ERRORLEVEL%

set "APP_SOURCE=tests\math3d_test.cpp"
set "APP_OUTPUT=math3d_test.exe"
call "code\big-dog-fw\build.bat" /silent /no-cls
if errorlevel 1 exit /b %ERRORLEVEL%

set "APP_SOURCE=tests\raster3d_test.cpp"
set "APP_OUTPUT=raster3d_test.exe"
call "code\big-dog-fw\build.bat" /silent /no-cls
if errorlevel 1 exit /b %ERRORLEVEL%

set "APP_SOURCE=tests\texture_test.cpp"
set "APP_OUTPUT=texture_test.exe"
call "code\big-dog-fw\build.bat" /silent /no-cls
if errorlevel 1 exit /b %ERRORLEVEL%

set "APP_SOURCE=tests\skin_test.cpp"
set "APP_OUTPUT=skin_test.exe"
call "code\big-dog-fw\build.bat" /silent /no-cls
if errorlevel 1 exit /b %ERRORLEVEL%

%APP_BUILD_DIR%\base_test.exe
if errorlevel 1 exit /b %ERRORLEVEL%

%APP_BUILD_DIR%\json_test.exe
if errorlevel 1 exit /b %ERRORLEVEL%

%APP_BUILD_DIR%\audio_test.exe
if errorlevel 1 exit /b %ERRORLEVEL%

%APP_BUILD_DIR%\font_test.exe
if errorlevel 1 exit /b %ERRORLEVEL%

%APP_BUILD_DIR%\render3d_test.exe
if errorlevel 1 exit /b %ERRORLEVEL%

%APP_BUILD_DIR%\scene3d_test.exe
if errorlevel 1 exit /b %ERRORLEVEL%

%APP_BUILD_DIR%\noise_test.exe
if errorlevel 1 exit /b %ERRORLEVEL%

%APP_BUILD_DIR%\gltf_test.exe
if errorlevel 1 exit /b %ERRORLEVEL%

%APP_BUILD_DIR%\math3d_test.exe
if errorlevel 1 exit /b %ERRORLEVEL%

%APP_BUILD_DIR%\raster3d_test.exe
if errorlevel 1 exit /b %ERRORLEVEL%

%APP_BUILD_DIR%\texture_test.exe
if errorlevel 1 exit /b %ERRORLEVEL%

%APP_BUILD_DIR%\skin_test.exe
exit /b %ERRORLEVEL%

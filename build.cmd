@echo off
rem Adapted from ZZZ-in-C (Apache-2.0) for KKS viewer builds.
setlocal
set "VSLANG=1033"
set "VSCMD_SKIP_SENDTELEMETRY=1"
cd /d "%~dp0"
set "TEMP=%CD%\.local\tmp"
set "TMP=%TEMP%"
if not exist "%TEMP%" mkdir "%TEMP%"
if not defined VSCMD_VER (
  for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do call "%%i\VC\Auxiliary\Build\vcvars64.bat" >nul
)
if not defined VSCMD_VER exit /b 1
set "PATH=%VSINSTALLDIR%Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%VSINSTALLDIR%Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON || exit /b 1
set "REBUILD="
if /i "%1"=="rebuild" set "REBUILD=--clean-first"
cmake --build build %REBUILD% || exit /b 1
ctest --test-dir build --output-on-failure || exit /b 1
if /i "%1"=="dist" (
  cmake --install build --prefix dist || exit /b 1
  cmake -Droot="%CD%\dist" -P cmake/portable.cmake || exit /b 1

)
exit /b %errorlevel%

@echo off
setlocal EnableExtensions EnableDelayedExpansion
cd /d "%~dp0.."
chcp 65001 >nul 2>nul

echo ============================================
echo  FFXV Native Environment Editor v1.1.1 - Core Build
echo ============================================
echo.
echo Project directory:
echo %CD%
echo.

where cmake >nul 2>nul || (echo [ERROR] CMake was not found in PATH.& pause& exit /b 1)
where git >nul 2>nul || (echo [ERROR] Git was not found in PATH.& pause& exit /b 1)

echo [OK] CMake:
cmake --version | findstr /B /C:"cmake version"
echo [OK] Git:
where git
echo.

set "GENERATOR="
for /f "delims=" %%G in ('cmake --help ^| findstr /C:"Visual Studio 18 2026"') do set "GENERATOR=Visual Studio 18 2026"
if not defined GENERATOR for /f "delims=" %%G in ('cmake --help ^| findstr /C:"Visual Studio 17 2022"') do set "GENERATOR=Visual Studio 17 2022"
if not defined GENERATOR (echo [ERROR] No supported Visual Studio generator found.& cmake --help ^| findstr /C:"Visual Studio"& pause& exit /b 1)

echo [OK] Generator: %GENERATOR%
if exist build_core rmdir /s /q build_core

echo [1/2] Configuring project...
cmake -S . -B build_core -G "%GENERATOR%" -A x64 -DFFXV_NATIVE_BUILD_SAMPLE_PLUGIN=OFF > build_core_config.log 2>&1
if errorlevel 1 (echo [ERROR] CMake configuration failed.& type build_core_config.log& pause& exit /b 1)

echo [2/2] Building Release...
cmake --build build_core --config Release --target FFXVNative --parallel > build_core_release.log 2>&1
if errorlevel 1 (echo [ERROR] Build failed.& type build_core_release.log& pause& exit /b 1)

echo.
echo ============================================
echo BUILD COMPLETE
echo ============================================
echo   %CD%\build_core\dist\dinput8.dll
echo   %CD%\build_core\dist\FFXVNative\
echo.
echo Build product: dinput8.dll + FFXVNative folder.
echo.
pause
endlocal

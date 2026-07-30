@echo off
setlocal

cd /d "%~dp0"

echo ========================================
echo GD32F303TEST O1/O2 firmware build
echo ========================================
echo.

powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\build.ps1" -FirmwareRole all
set "BUILD_EXIT_CODE=%ERRORLEVEL%"

echo.
if "%BUILD_EXIT_CODE%"=="0" (
    echo Build succeeded.
    echo.
    echo Output files:
    echo   build\gd32f303test-o1.hex
    echo   build\gd32f303test-o1.bin
    echo   build\gd32f303test-o1.elf
    echo   build\gd32f303test-o2.hex
    echo   build\gd32f303test-o2.bin
    echo   build\gd32f303test-o2.elf
) else (
    echo Build failed. Exit code: %BUILD_EXIT_CODE%
)

echo.
if not defined NO_PAUSE pause
exit /b %BUILD_EXIT_CODE%

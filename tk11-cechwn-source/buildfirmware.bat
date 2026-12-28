@echo off
setlocal

cd /d "%~dp0" || exit /b 1

where cmake >nul 2>&1 || goto :missing_tools
where ninja >nul 2>&1 || goto :missing_tools
where arm-none-eabi-gcc >nul 2>&1 || goto :missing_tools
where arm-none-eabi-objcopy >nul 2>&1 || goto :missing_tools
where arm-none-eabi-size >nul 2>&1 || goto :missing_tools

cmake -S "%~dp0." -B "%~dp0build" -G Ninja
if errorlevel 1 exit /b 1

cmake --build "%~dp0build"
if errorlevel 1 exit /b 1

if not exist "%~dp0build\tk11-cechwn.bin" (
    echo ERROR: Build completed without creating tk11-cechwn.bin.
    exit /b 1
)

echo Firmware image: "%~dp0build\tk11-cechwn.bin"
exit /b 0

:missing_tools
echo ERROR: Install CMake, Ninja, and the GNU Arm Embedded Toolchain, then add them to PATH.
exit /b 1

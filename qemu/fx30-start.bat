@echo off
setlocal
if not defined FX30_WSL_DISTRO set "FX30_WSL_DISTRO=Ubuntu-22.04"
if "%~1"=="--help" (
    echo Usage: fx30-start.bat [--port PORT] [--settle SECONDS] [--power-save-off]
    echo Set FX30_WSL_DISTRO to override Ubuntu-22.04.
    exit /b 0
)
wsl --shutdown
if errorlevel 1 exit /b %errorlevel%
timeout /t 10 /nobreak >nul
wsl -d "%FX30_WSL_DISTRO%" -u root -- bash /root/fx30-web.sh --open-browser %*
if errorlevel 1 (
    echo FX30 QEMU failed. Install the kit and stage the firmware as described in docs/qemu.md.
    pause
    exit /b 1
)

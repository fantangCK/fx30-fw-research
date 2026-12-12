@echo off
setlocal
if not defined FX30_WSL_DISTRO set "FX30_WSL_DISTRO=Ubuntu"
if "%~1"=="--help" (
    echo Usage: fx30-start.bat [profile] [--port PORT] [--settle SECONDS] [--power-save-off]
    echo Profiles: -stock ^(default^), -ramfx, -still, movie, raw, cp-probe
    echo The console opens in a browser. Set FX30_WSL_DISTRO to override Ubuntu.
    exit /b 0
)
wsl --shutdown
if errorlevel 1 exit /b %errorlevel%
%SystemRoot%\System32\timeout.exe /t 10 /nobreak >nul
if errorlevel 1 exit /b %errorlevel%
wsl -d "%FX30_WSL_DISTRO%" -u root --cd "%~dp0." -- bash ./start.sh %* --web --open-browser
if errorlevel 1 (
    echo FX30 QEMU failed. Install the kit and stage the firmware as described in docs/qemu.md.
    pause
    exit /b 1
)
exit /b 0

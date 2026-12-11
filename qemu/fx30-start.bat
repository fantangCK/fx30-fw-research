@echo off
rem Use the same launcher and profiles as the WSL terminal.
wsl -d Ubuntu -u root --cd "%~dp0." -- bash ./start.sh %*
exit /b %errorlevel%

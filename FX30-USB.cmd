@echo off
setlocal
pushd "%~dp0" || exit /b 1
if exist ".venv\Scripts\python.exe" (
    ".venv\Scripts\python.exe" -B fx30.py driver menu
) else (
    python -B fx30.py driver menu
)
set "rc=%errorlevel%"
popd
if not "%rc%"=="0" pause
exit /b %rc%

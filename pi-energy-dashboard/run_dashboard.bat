@echo off
setlocal
cd /d "%~dp0"
echo [1/6] Working directory: %cd%

where python >nul 2>&1
if errorlevel 1 (
  echo ERROR: Python not found in PATH.
  echo Install Python and reopen terminal.
  pause
  exit /b 1
)

if not exist ".venv\Scripts\python.exe" (
  echo [2/6] Creating virtual environment...
  python -m venv .venv
  if errorlevel 1 (
    echo ERROR: Failed to create virtual environment.
    pause
    exit /b 1
  )
) else (
  echo [2/6] Virtual environment exists.
)

echo [3/6] Installing dependencies...
.venv\Scripts\python.exe -m pip install -r requirements.txt > install.log 2>&1
if errorlevel 1 (
  echo ERROR: Dependency install failed. See install.log
  pause
  exit /b 1
)

echo [4/6] Freeing port 5000 if in use...
for /f "tokens=5" %%a in ('netstat -ano ^| findstr :5000 ^| findstr LISTENING') do (
  taskkill /PID %%a /F >nul 2>&1
)

echo [5/6] Starting dashboard...
echo URL: http://127.0.0.1:5000
echo Press Ctrl+C to stop.
echo.

echo [6/6] Launching app.py
.venv\Scripts\python.exe app.py
if errorlevel 1 (
  echo.
  echo ERROR: App crashed. Check messages above.
  pause
  exit /b 1
)

endlocal

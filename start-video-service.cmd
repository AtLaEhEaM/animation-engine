@echo off
rem Makes the videos that wait in the queue, until this window is closed. The dashboard starts it with a button.
title Video service - close this window to stop making videos
cd /d "%~dp0"
where python >nul 2>nul || (echo Python is missing. Install Python 3.12 from https://www.python.org and start this again.& pause & exit /b 1)
python -c "import fastapi, httpx, keyring, numpy, onnx, kokoro_onnx, PIL, psutil, uvicorn, jsonschema" 2>nul || (echo Some Python packages are missing. Get them once with:& echo   python -m pip install -r orchestrator\requirements.txt& pause & exit /b 1)
python -m orchestrator serve
if errorlevel 1 pause

@echo off
rem Makes the videos that wait in the queue, until this window is closed. The dashboard starts it by itself.
rem The first start gets what is missing: Python packages into .venv, FFmpeg, the voices and llama.cpp.
title Video service - close this window to stop making videos
cd /d "%~dp0"
if exist .venv\Scripts\python.exe goto ready
echo Preparing the video service for the first time ...
where py >nul 2>nul && (py -3 -m venv .venv) || (python -m venv .venv)
if exist .venv\Scripts\python.exe goto ready
echo.
echo Python is missing. Install Python 3.12 or newer from https://www.python.org/downloads/ and start this again.
pause
exit /b 1
:ready
.venv\Scripts\python.exe tools\setup.py || (pause & exit /b 1)
.venv\Scripts\python.exe -m orchestrator serve
if errorlevel 1 pause

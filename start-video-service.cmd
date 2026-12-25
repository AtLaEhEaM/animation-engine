@echo off
rem Makes the videos that wait in the queue, until this window is closed. The dashboard starts it by itself.
rem The first start gets what is missing: Python packages into .venv, FFmpeg, the voices and llama.cpp.
title Video service - close this window to stop making videos
cd /d "%~dp0"
if exist .venv\Scripts\python.exe goto ready
echo Preparing the video service for the first time ...
rem The voices need Python 3.11, 3.12 or 3.13.
for %%v in (3.13 3.12 3.11) do if not exist .venv\Scripts\python.exe py -%%v -m venv .venv >nul 2>nul
if exist .venv\Scripts\python.exe goto ready
python -c "import sys; sys.exit(not (3, 11) <= sys.version_info[:2] <= (3, 13))" >nul 2>nul && python -m venv .venv
if exist .venv\Scripts\python.exe goto ready
echo.
echo This needs Python 3.11, 3.12 or 3.13. A newer one does not work yet, but can stay installed.
choice /m "Install Python 3.13 now"
if errorlevel 2 goto missing
winget install --exact --id Python.Python.3.13 --scope user
if exist "%LocalAppData%\Programs\Python\Python313\python.exe" "%LocalAppData%\Programs\Python\Python313\python.exe" -m venv .venv
if exist .venv\Scripts\python.exe goto ready
:missing
echo Install Python 3.13 from https://www.python.org/downloads/ and start this again.
pause
exit /b 1
:ready
.venv\Scripts\python.exe tools\setup.py || (pause & exit /b 1)
.venv\Scripts\python.exe -m orchestrator serve
if errorlevel 1 pause

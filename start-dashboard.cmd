@echo off
rem Double-click to open the dashboard in the browser. It runs until this window is closed.
cd /d "%~dp0"
if exist dashboard\app\dashboard.exe (
    dashboard\app\dashboard.exe --open
) else (
    where dotnet >nul 2>nul || (echo The dashboard is not built yet. Use the packaged version, or install the .NET 10 SDK and start this again.& pause & exit /b 1)
    dotnet run --project dashboard -c Release -- --open
)
if errorlevel 1 pause

#!/bin/bash
# Opens the dashboard in the browser. It runs until this window is closed.
cd "$(dirname "$(readlink -f "$0")")" || exit 1
if [ -x dashboard/app/dashboard ]; then
    exec dashboard/app/dashboard --open
fi
command -v dotnet >/dev/null || { echo "The dashboard is not built yet. Use the packaged version, or install the .NET 10 SDK and start this again."; exit 1; }
exec dotnet run --project dashboard -c Release -- --open

#!/bin/bash
# Makes the Linux download out of a finished build (cmake --preset linux) and the .NET 10 SDK.
# Usage: tools/package_linux.sh <empty folder>. It then holds the package, its SHA-256, install.sh and the text file with the command.
set -e
cd "$(dirname "$0")/.."
out=$(realpath -m "$1") name=animation-engine-linux-x64.tar.gz
mkdir -p "$out/AnimationEngine/engine/bin"
in=$out/AnimationEngine
strip -o "$in/engine/bin/animator" engine/bin/animator
git archive HEAD templates assets examples schemas documentation orchestrator tools README.md SPEC.md AGENTS.md config.example.json start-dashboard.sh start-video-service.sh animation-engine | tar -x -C "$in"
{ git describe --tags --always; git rev-parse HEAD; } >"$in/version.txt"
dotnet publish dashboard -c Release -r linux-x64 --self-contained -p:PublishSingleFile=true -p:DebugType=none -o "$in/dashboard/app"
tar -czf "$out/$name" -C "$out" AnimationEngine
rm -rf "$in"
(cd "$out" && sha256sum "$name" >"$name.sha256")
cp tools/install-linux.sh "$out/install.sh"
cp tools/cachyos-command.txt "$out/INSTALL-CACHYOS.txt"

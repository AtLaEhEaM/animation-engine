#!/bin/bash
# Puts this freshly unpacked version into the folder given, over an older one. Keeps everything that is not part of the
# program: jobs, settings, database, notes, config.json, what was downloaded into tools, and artwork that was added.
set -e
from=$(dirname "$(dirname "$(readlink -f "$0")")") to=$1
if [ -f "$to/assets/manifest.json" ]; then cp "$to/assets/manifest.json" "$to/assets/manifest.old.json"; fi
# Files that a new version no longer has must not stay behind.
rm -rf "$to/orchestrator" "$to/engine" "$to/dashboard" "$to/schemas" "$to/documentation" "$to/examples"
cp -a "$from/." "$to/"
if [ -f "$to/assets/manifest.old.json" ]; then
    "$to/.venv/bin/python" "$to/tools/keep_assets.py" "$to/assets"
    rm "$to/assets/manifest.old.json"
fi
if [ ! -f "$to/config.json" ]; then
    # No model yet, and no look-ups in Wikipedia, which wants a contact.
    sed -e 's/"model_folder": ".*"/"model_folder": ""/' -e 's/"provider": "wikipedia"/"provider": "none"/' "$to/config.example.json" >"$to/config.json"
fi

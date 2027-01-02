#!/bin/bash
# Makes the videos that wait in the queue. The dashboard starts it by itself, with --quiet: then it writes to
# database/video_service.log. The first start gets what is missing: a Python of its own, FFmpeg, the voices and llama.cpp.
#   --setup  only gets what is missing
cd "$(dirname "$(readlink -f "$0")")" || exit 1
mkdir -p database
if [ "$1" = --quiet ]; then
    [ -f database/video_service.log ] && mv -f database/video_service.log database/video_service.old.log
    exec >database/video_service.log 2>&1 </dev/null
fi
UV=0.14.0 UV_SHA256=5ef099434875a9c9178db4c6d058b829f9b0619aaf9258ee38dec848acc216b9
fail() { echo "$1" >&2; exit 1; }

# The voices need Python 3.11 to 3.13, and the system's is often newer. This one lies in tools/python and changes nothing else.
if ! .venv/bin/python -c "" 2>/dev/null; then
    echo "Getting Python for the video service. This happens once ..."
    if [ ! -x tools/uv/uv ]; then
        new=$(mktemp -d) || exit 1
        trap 'rm -rf "$new"' EXIT
        curl -fL --retry 3 --progress-bar -o "$new/uv.tar.gz" "https://github.com/astral-sh/uv/releases/download/$UV/uv-x86_64-unknown-linux-gnu.tar.gz" || fail "The download of uv failed. Check the internet connection and start this again."
        echo "$UV_SHA256  $new/uv.tar.gz" | sha256sum --check --quiet || fail "uv is not the pinned file. Nothing was installed."
        mkdir -p tools/uv && tar -xzf "$new/uv.tar.gz" -C tools/uv --strip-components=1 || fail "uv could not be unpacked."
    fi
    UV_PYTHON_INSTALL_DIR=$PWD/tools/python UV_PYTHON_PREFERENCE=only-managed tools/uv/uv --no-config --no-cache venv --clear --seed --python 3.13 .venv || fail "Python could not be installed. Check the internet connection and start this again."
fi
.venv/bin/python tools/setup.py || exit 1
[ "$1" = --setup ] && exit
exec .venv/bin/python -m orchestrator serve

#!/bin/bash
# Installs the Animation Engine into ~/AnimationEngine and starts it. Made for CachyOS and other Arch systems.
# Running it again updates the program and keeps videos, settings, notes and added artwork.
# Nothing outside that folder changes, except a menu entry and, if it is missing, the package vulkan-icd-loader.
#   AE_HOME    another folder to install into
#   AE_SOURCE  another place to download from
set -o pipefail
SOURCE=${AE_SOURCE:-https://github.com/AtLaEhEaM/animation-engine/releases/latest/download}
TARGET=${AE_HOME:-$HOME/AnimationEngine}
PACKAGE=animation-engine-linux-x64.tar.gz

say() { printf '\n\033[1m%s\033[0m\n' "$1"; }

fail() {
    trap - EXIT
    say "The installation stopped: $1"
    if [ -x "$TARGET/animation-engine" ]; then
        cp -f "$LOG" "$TARGET/install.log" 2>/dev/null
        "$TARGET/animation-engine" report >/dev/null 2>&1 && cp -f "$TARGET/report.txt" "$REPORT"
    fi
    [ -s "$REPORT" ] || { { grep PRETTY_NAME /etc/os-release; uname -srm; nvidia-smi 2>&1 | head -15; tail -n 100 "$LOG"; } >"$REPORT" 2>/dev/null; }
    echo "Send this file to get help: $REPORT"
    echo "You can run the same command again. What was downloaded already is kept."
    sleep 0.3  # Until the log has everything.
    exit 1
}

fetch() {  # fetch <name> <file>
    curl -fL --retry 3 --progress-bar -o "$2" "$SOURCE/$1" 2>"$SCREEN" || fail "$1 could not be downloaded from $SOURCE. Check the internet connection."
}

main() {
    [ "$(id -u)" != 0 ] || { echo "Run this as yourself, without sudo."; exit 1; }
    LOG=$(mktemp) REPORT=$HOME/animation-engine-report.txt SCREEN=/dev/stderr
    rm -f "$REPORT"
    { : >/dev/tty; } 2>/dev/null && SCREEN=/dev/tty
    exec > >(tee -a "$LOG") 2>&1
    trap 'cp -f "$LOG" "$TARGET/install.log" 2>/dev/null; rm -f "$LOG"; [ -n "$new" ] && rm -rf "$new"' EXIT
    trap 'exit 130' INT

    [ "$(uname -sm)" = "Linux x86_64" ] || fail "this is only for Linux on a 64-bit Intel or AMD processor."
    if [ -e "$TARGET" ] && [ ! -f "$TARGET/templates/theme.json" ] && [ -n "$(ls -A "$TARGET" 2>/dev/null)" ]; then
        fail "$TARGET exists already and is something else. Rename that folder first."
    fi

    say "Animation Engine"
    if [ -f "$TARGET/templates/theme.json" ]; then
        echo "This updates the engine in $TARGET. Your videos and settings stay as they are."
    else
        echo "This installs the engine into $TARGET. It downloads about 1 GB:"
        echo "  the engine, a Python of its own with packages, FFmpeg, llama.cpp, and the Kokoro voices (350 MB)."
        echo "Your language model is looked for on all drives, also those of Windows, which are only read. None is downloaded."
        echo "If your Qwen3-TTS voices are found too, they need about 3 GB more of packages."
        [ "$(df --output=avail -B1M "$HOME" | tail -1)" -gt 14000 ] || echo "Note: the disk has less than 14 GB free. The engine needs 4, the Qwen3-TTS voices 9 more."
    fi
    while read -r -t 0.1 _; do :; done  # What was pasted along with the command is not an answer.
    read -r -p "Press Enter to go on, or Ctrl+C to stop. " _ || true

    # llama.cpp draws on this library to use the graphics card. It comes with most desktops.
    if ! ldconfig -p | grep 'libvulkan\.so\.1 ' >/dev/null; then  # Not grep -q: it stops early, and with pipefail that counts as missing.
        say "A system package is missing: vulkan-icd-loader. Your password may be needed."
        sudo pacman -S --needed --noconfirm vulkan-icd-loader || fail "vulkan-icd-loader could not be installed. Update the system with \"sudo pacman -Syu\", restart, and run this again."
    fi
    if lspci 2>/dev/null | grep -i 'vga.*nvidia\|3d.*nvidia' >/dev/null && ! nvidia-smi >/dev/null 2>&1; then
        echo "Note: the NVIDIA driver does not answer, so everything will run on the processor, which is slow. CachyOS can install it with: sudo chwd -a"
    fi

    say "1 of 4: the engine"
    mkdir -p "$TARGET" || fail "$TARGET could not be made."
    new=$(mktemp -d "$TARGET/.new.XXXXXX") || fail "$TARGET cannot be written to."
    fetch "$PACKAGE.sha256" "$new/$PACKAGE.sha256"
    if [ "$(cut -d' ' -f1 "$new/$PACKAGE.sha256")" != "$(cat "$TARGET/.package" 2>/dev/null)" ]; then
        fetch "$PACKAGE" "$new/$PACKAGE"
        (cd "$new" && sha256sum --check --quiet "$PACKAGE.sha256") || fail "the download was damaged."
        mkdir "$new/files" && tar -xzf "$new/$PACKAGE" -C "$new/files" --strip-components=1 || fail "the download could not be unpacked."
        [ -x "$TARGET/animation-engine" ] && "$TARGET/animation-engine" stop
        "$new/files/tools/put_in_place.sh" "$TARGET" || fail "the new files could not be put into $TARGET."
        cut -d' ' -f1 "$new/$PACKAGE.sha256" >"$TARGET/.package"
    else
        echo "The newest version is there already."
    fi
    rm -rf "$new"
    cd "$TARGET" || fail "$TARGET cannot be opened."

    say "2 of 4: Python, FFmpeg, voices and llama.cpp"
    ./start-video-service.sh --setup || fail "not everything could be downloaded."

    say "3 of 4: your models"
    .venv/bin/python tools/choose_model.py --auto || fail "the language model could not be set up."

    say "4 of 4: a check"
    .venv/bin/python -m orchestrator doctor
    timeout 60 tools/llama/llama-server --list-devices 2>/dev/null
    mkdir -p "$HOME/.local/share/applications"
    cat >"$HOME/.local/share/applications/animation-engine.desktop" <<END
[Desktop Entry]
Type=Application
Name=Animation Engine
Comment=Makes educational videos
Exec="$TARGET/animation-engine"
Icon=video-x-generic
Terminal=true
Categories=AudioVideo;
END

    say "Installed. The dashboard opens in your browser now."
    echo "Later, start it from the menu (Animation Engine) or with: $TARGET/animation-engine"
    echo "Another model: $TARGET/animation-engine model 8b   (or 35b, or nothing for a list)"
    echo "If something does not work: $TARGET/animation-engine report"
    cp -f "$LOG" install.log
    [ -n "$AE_NO_START" ] || exec ./animation-engine
}
main "$@"

"""Downloads the pinned llama.cpp for Windows into tools/llama, where the engine looks for it. It runs the language model.

Usage: python tools/get_llama.py [--build cuda|vulkan] [--if-needed]

Without --build, it takes the one for NVIDIA graphics cards if there is such a card, otherwise the one for all others.
--if-needed does nothing if the settings say that another program runs the model. Versions and SHA-256 are in
tools/llama.lock.json. On Linux, put your own llama-server on the PATH.
"""
import argparse, hashlib, json, shutil, sys, urllib.request, zipfile
from pathlib import Path

TOOLS = Path(__file__).resolve().parent
TARGET = TOOLS / "llama"


def sha256(path):
    with open(path, "rb") as file:
        return hashlib.file_digest(file, "sha256").hexdigest()


def needed():
    settings = next(path for path in (TOOLS.parent / "config.json", TOOLS.parent / "config.example.json") if path.exists())
    try:
        return json.loads(settings.read_text("utf-8"))["llm"].get("provider") == "gguf"
    except (ValueError, KeyError):
        return False  # The orchestrator says what is wrong with the settings.


def main():
    lock = json.loads((TOOLS / "llama.lock.json").read_text("utf-8"))
    options = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    options.add_argument("--build", choices=lock["builds"])
    options.add_argument("--if-needed", action="store_true")
    options.add_argument("--anyway", action="store_true", help="also on other systems than Windows, to test the download")
    given = options.parse_args()
    if given.if_needed and not needed():
        return
    if sys.platform != "win32" and not given.anyway:
        sys.exit("This build is for Windows. On Linux, put llama-server on the PATH.")
    mark = TARGET / "installed.txt"
    have = mark.read_text().split() if mark.exists() else ["", ""]
    build = given.build or (have[1] if have[0] == lock["version"] else "") or ("cuda" if shutil.which("nvidia-smi") else "vulkan")
    if have == [lock["version"], build]:
        if not given.if_needed:
            print(f"llama.cpp {lock['version']} ({build}) is already there.")
        return
    wanted, fresh = lock["builds"][build], TOOLS / "llama.new"
    print(f"Getting llama.cpp for {wanted['for']}, about {wanted['megabytes']} MB. This happens once.", flush=True)
    shutil.rmtree(fresh, ignore_errors=True)
    fresh.mkdir()
    try:
        for name, hash in wanted["files"].items():
            archive = fresh / "download.zip"
            urllib.request.urlretrieve(lock["source"] + name, archive)
            if sha256(archive) != hash:
                sys.exit(f"{name} is not the pinned file. Nothing was installed.")
            with zipfile.ZipFile(archive) as files:
                files.extractall(fresh)
            archive.unlink()
        (fresh / "installed.txt").write_text(f"{lock['version']} {build}")
        shutil.rmtree(TARGET, ignore_errors=True)
        fresh.replace(TARGET)
    finally:
        shutil.rmtree(fresh, ignore_errors=True)
    print(f"llama.cpp {lock['version']} is in {TARGET}")


if __name__ == "__main__":
    main()

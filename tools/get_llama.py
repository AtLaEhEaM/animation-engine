"""Downloads the pinned llama.cpp for Windows or Linux into tools/llama, where the engine looks for it. It runs the language model.

Usage: python tools/get_llama.py [--build cuda|vulkan] [--if-needed]

Without --build, it takes the one for NVIDIA graphics cards if there is such a card, otherwise the one for all others.
On Linux there is one build, which uses every graphics card through Vulkan. For another one, such as your own with CUDA,
set paths.llama_server in config.json.
--if-needed does nothing if the settings say that another program runs the model. Versions and SHA-256 are in
tools/llama.lock.json.
"""
import argparse, hashlib, json, shutil, sys, tarfile, urllib.request, zipfile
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
    given = options.parse_args()
    if given.if_needed and not needed():
        return
    if sys.platform not in ("win32", "linux"):
        sys.exit("There are builds for Windows and Linux. Put your own llama-server on the PATH.")
    mark = TARGET / "installed.txt"
    have = mark.read_text().split() if mark.exists() else ["", ""]
    build = "linux" if sys.platform == "linux" else given.build or (have[1] if have[0] == lock["version"] else "") or ("cuda" if shutil.which("nvidia-smi") else "vulkan")
    if have == [lock["version"], build]:
        if not given.if_needed:
            print(f"llama.cpp {lock['version']} ({build}) is already there.")
        return
    wanted, fresh = lock["linux"] if build == "linux" else lock["builds"][build], TOOLS / "llama.new"
    print(f"Getting llama.cpp for {wanted['for']}, about {wanted['megabytes']} MB. This happens once.", flush=True)
    shutil.rmtree(fresh, ignore_errors=True)
    fresh.mkdir()
    try:
        for name, hash in wanted["files"].items():
            archive = fresh / "download.part"
            urllib.request.urlretrieve(lock["source"] + name, archive)
            if sha256(archive) != hash:
                sys.exit(f"{name} is not the pinned file. Nothing was installed.")
            if build == "linux":
                with tarfile.open(archive) as files:
                    files.extractall(fresh, filter=lambda entry, to: tarfile.data_filter(entry.replace(name=entry.name.partition("/")[2] or "."), to))
            else:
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

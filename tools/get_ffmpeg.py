"""Downloads the pinned FFmpeg for Windows into tools/ffmpeg, where the engine looks for it.

Usage: python tools/get_ffmpeg.py

The version and its SHA-256 are in tools/ffmpeg.lock.json. On Linux, install FFmpeg from the system's packages.
"""
import hashlib, json, sys, urllib.request, zipfile
from pathlib import Path

TOOLS = Path(__file__).resolve().parent
TARGET = TOOLS / "ffmpeg" / "bin"


def sha256(path):
    with open(path, "rb") as file:
        return hashlib.file_digest(file, "sha256").hexdigest()


def main():
    lock = json.loads((TOOLS / "ffmpeg.lock.json").read_text("utf-8"))
    if sys.platform != "win32" and "--anyway" not in sys.argv:
        sys.exit("This build is for Windows. On Linux, use for example: sudo apt install ffmpeg")
    if all((TARGET / name).is_file() and sha256(TARGET / name) == wanted for name, wanted in lock["files"].items()):
        print(f"FFmpeg {lock['version']} is already there.")
        return
    TARGET.mkdir(parents=True, exist_ok=True)
    archive = TARGET.parent / "download.zip"
    print(f"Downloading FFmpeg {lock['version']} (about 105 MB) ...")
    try:
        urllib.request.urlretrieve(lock["url"], archive)
        if sha256(archive) != lock["sha256"]:
            sys.exit("The download is not the pinned file. Nothing was installed.")
        with zipfile.ZipFile(archive) as files:
            for entry in files.namelist():
                name = entry.rsplit("/", 1)[-1]
                if name in lock["files"] or name == "LICENSE":
                    (TARGET if name in lock["files"] else TARGET.parent).joinpath(name).write_bytes(files.read(entry))
    finally:
        archive.unlink(missing_ok=True)
    wrong = [name for name, wanted in lock["files"].items() if sha256(TARGET / name) != wanted]
    if wrong:
        sys.exit(f"Not as expected: {', '.join(wrong)}")
    print(f"FFmpeg {lock['version']} is in {TARGET}")


if __name__ == "__main__":
    main()

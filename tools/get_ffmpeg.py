"""Downloads the pinned FFmpeg for Windows or Linux into tools/ffmpeg, where the engine looks for it.

Usage: python tools/get_ffmpeg.py

The version and its SHA-256 are in tools/ffmpeg.lock.json.
"""
import hashlib, json, sys, tarfile, urllib.request, zipfile
from pathlib import Path

TOOLS = Path(__file__).resolve().parent
TARGET = TOOLS / "ffmpeg" / "bin"


def sha256(path):
    with open(path, "rb") as file:
        return hashlib.file_digest(file, "sha256").hexdigest()


def unpacked(archive):
    """The name and content of every file in it."""
    if zipfile.is_zipfile(archive):
        with zipfile.ZipFile(archive) as files:
            yield from ((name, lambda: files.read(name)) for name in files.namelist())
    else:
        with tarfile.open(archive) as files:
            yield from ((entry.name, lambda: files.extractfile(entry).read()) for entry in files if entry.isfile())


def main():
    lock = json.loads((TOOLS / "ffmpeg.lock.json").read_text("utf-8"))
    if sys.platform == "linux":
        lock = lock["linux"]
    elif sys.platform != "win32":
        sys.exit("There is a build for Windows and one for Linux. Install FFmpeg from your system's packages.")
    if all((TARGET / name).is_file() and sha256(TARGET / name) == wanted for name, wanted in lock["files"].items()):
        print(f"FFmpeg {lock['version']} is already there.")
        return
    TARGET.mkdir(parents=True, exist_ok=True)
    archive = TARGET.parent / "download.part"
    print(f"Downloading FFmpeg {lock['version']} (105 to 150 MB) ...")
    try:
        urllib.request.urlretrieve(lock["url"], archive)
        if sha256(archive) != lock["sha256"]:
            sys.exit("The download is not the pinned file. Nothing was installed.")
        for entry, content in unpacked(archive):
            name = entry.rsplit("/", 1)[-1]
            if name in lock["files"] or name in ("LICENSE", "LICENSE.txt"):
                to = (TARGET if name in lock["files"] else TARGET.parent) / name
                to.write_bytes(content())
                if name in lock["files"]:
                    to.chmod(0o755)
    finally:
        archive.unlink(missing_ok=True)
    wrong = [name for name, wanted in lock["files"].items() if sha256(TARGET / name) != wanted]
    if wrong:
        sys.exit(f"Not as expected: {', '.join(wrong)}")
    print(f"FFmpeg {lock['version']} is in {TARGET}")


if __name__ == "__main__":
    main()

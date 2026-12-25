"""Downloads the voice model Kokoro and its stock voices into tools/kokoro, where the pipeline looks for them.

Usage: python tools/get_kokoro.py

About 350 MB. The files are the release "model-files-v1.0" of github.com/thewh1teagle/kokoro-onnx, pinned here by
SHA-256. Kokoro is under the Apache 2.0 licence.
"""
import hashlib, sys, urllib.request
from pathlib import Path

TARGET = Path(__file__).resolve().parent / "kokoro"
SOURCE = "https://github.com/thewh1teagle/kokoro-onnx/releases/download/model-files-v1.0/"
FILES = {"kokoro-v1.0.onnx": "7d5df8ecf7d4b1878015a32686053fd0eebe2bc377234608764cc0ef3636a6c5", "voices-v1.0.bin": "bca610b8308e8d99f32e6fe4197e7ec01679264efed0cac9140fe9c29f1fbf7d"}


def sha256(path):
    with open(path, "rb") as file:
        return hashlib.file_digest(file, "sha256").hexdigest()


def main():
    TARGET.mkdir(exist_ok=True)
    for name, wanted in FILES.items():
        if (TARGET / name).is_file() and sha256(TARGET / name) == wanted:
            print(f"{name} is already there.")
            continue
        print(f"Downloading {name} ...")
        part = TARGET / (name + ".part")
        try:
            urllib.request.urlretrieve(SOURCE + name, part)
            if sha256(part) != wanted:
                sys.exit(f"{name} is not the pinned file. Nothing was installed.")
            part.replace(TARGET / name)
        finally:
            part.unlink(missing_ok=True)
    print(f"Kokoro is in {TARGET}")


if __name__ == "__main__":
    main()

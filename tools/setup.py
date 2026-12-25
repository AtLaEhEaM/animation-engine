"""Gets everything the video service needs that is not there yet: Python packages, FFmpeg, the voices
and llama.cpp, which runs the language model.

start-video-service.cmd runs this at every start. If nothing is missing, it takes a moment and says nothing.
Usage: <python of .venv> tools/setup.py
"""
import hashlib, subprocess, sys
from pathlib import Path

HOME = Path(__file__).resolve().parent.parent


def run(*command):
    if subprocess.run([sys.executable, *command], cwd=HOME).returncode:
        sys.exit("\nThat did not work. Check the internet connection and start this again. What was fetched already is kept.")


def packages():
    wanted = HOME / "orchestrator/requirements.txt"
    done, mark = Path(sys.prefix) / "installed.txt", hashlib.sha256(wanted.read_bytes()).hexdigest()
    if done.exists() and done.read_text() == mark:
        return
    print("Getting the Python packages. This happens once and takes a few minutes ...", flush=True)
    run("-m", "pip", "install", "--disable-pip-version-check", "--quiet", "-r", str(wanted))
    done.write_text(mark)


def main():
    if sys.prefix == sys.base_prefix:
        sys.exit("Run this with the Python in .venv, so that nothing else on the computer changes.")
    packages()
    if sys.platform == "win32" and not all((HOME / "tools/ffmpeg/bin" / name).is_file() for name in ("ffmpeg.exe", "ffprobe.exe")):
        run("tools/get_ffmpeg.py")
    if not all((HOME / "tools/kokoro" / name).is_file() for name in ("kokoro-v1.0.onnx", "voices-v1.0.bin")):
        print("Getting the voices, about 350 MB. This happens once.", flush=True)
        run("tools/get_kokoro.py")
    if sys.platform == "win32":
        run("tools/get_llama.py", "--if-needed")


if __name__ == "__main__":
    main()

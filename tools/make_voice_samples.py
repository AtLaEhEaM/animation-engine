"""Speaks the sample line of every voice in templates/voices.json into assets/voices/<character>/<voice>.ogg.

Usage: python tools/make_voice_samples.py [--model kokoro-v1.0.onnx] [--voices voices-v1.0.bin]

Needs what tools/make_voices.py needs, and FFmpeg. Run it after a change to templates/voices.json.
"""
import argparse, json, subprocess, sys, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
from orchestrator.providers.tts import KokoroOnnx, QwenTts, Voices, save_line

DIRECTIONS = {"balthazar": "Speak in panic and disbelief, fast and high.", "octopus": "Speak in a smug, amused tone, slowly, with a hidden smile."}


def main():
    options = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    options.add_argument("--model", default=ROOT / "tools/kokoro/kokoro-v1.0.onnx")
    options.add_argument("--voices", default=ROOT / "tools/kokoro/voices-v1.0.bin")
    options.add_argument("--qwen-python", help="Python with the package qwen-tts, for the voices that act")
    options.add_argument("--qwen-model", help="folder of Qwen3-TTS-12Hz-1.7B-CustomVoice")
    options = options.parse_args()
    stock = KokoroOnnx(options.model, options.voices)
    voices = Voices(stock, QwenTts(options.qwen_python, options.qwen_model, stock))
    with tempfile.TemporaryDirectory() as folder:
        for who, offer in json.loads((ROOT / "templates/voices.json").read_text("utf-8"))["characters"].items():
            for voice in offer["voices"]:
                if voices.acts(voice["id"]) != bool(options.qwen_model):  # One kind at a time, so that approved samples stay as they are.
                    continue
                length = save_line(folder, "sample", offer["line"], voices.synthesize(offer["line"], voice["id"], voice["speed"], DIRECTIONS[who] if voices.acts(voice["id"]) else ""), voices.name_of(voice["id"]), voice["id"], voice["speed"])
                file = ROOT / "assets/voices" / who / f"{voice['id']}.ogg"
                file.parent.mkdir(parents=True, exist_ok=True)
                subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", Path(folder) / "sample.wav", "-map_metadata", "-1", "-fflags", "+bitexact", "-flags:a", "+bitexact", "-c:a", "libvorbis", "-q:a", "4", file], check=True)
                print(f"{length / 1000:5.1f} s  {file.relative_to(ROOT)}")

    voices.release()


if __name__ == "__main__":
    main()

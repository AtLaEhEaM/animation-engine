"""Speaks the sample line of every voice in templates/voices.json into assets/voices/<character>/<voice>.ogg.

Usage: python tools/make_voice_samples.py --model kokoro-v1.0.onnx --voices voices-v1.0.bin

Needs what tools/make_voices.py needs, and FFmpeg. Run it after a change to templates/voices.json.
"""
import argparse, json, subprocess

import numpy as np

from make_voices import ROOT, load, speak


def main():
    options = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    options.add_argument("--model", required=True)
    options.add_argument("--voices", required=True)
    options = options.parse_args()
    kokoro = load(options.model, options.voices)
    for who, offer in json.loads((ROOT / "templates/voices.json").read_text("utf-8"))["characters"].items():
        for voice in offer["voices"]:
            samples, rate, _, _ = speak(kokoro, offer["line"], voice["id"], voice["speed"])
            file = ROOT / "assets/voices" / who / f"{voice['id']}.ogg"
            file.parent.mkdir(parents=True, exist_ok=True)
            subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "f32le", "-ar", str(rate), "-ac", "1", "-i", "-", "-map_metadata", "-1", "-fflags", "+bitexact", "-flags:a", "+bitexact", "-c:a", "libvorbis", "-q:a", "4", file], input=samples.astype(np.float32).tobytes(), check=True)
            print(f"{len(samples) / rate:5.1f} s  {file.relative_to(ROOT)}")


if __name__ == "__main__":
    main()

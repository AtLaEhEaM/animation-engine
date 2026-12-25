"""Speaks the dialogue of a project with Kokoro and writes the voice files, the word times and the line lengths.

Usage: python tools/make_voices.py <project> --model kokoro-v1.0.onnx --voices voices-v1.0.bin
                                   [--cast balthazar=am_puck:1.0 octopus=bm_george:1.05] [--line line_01 ...]

Needs: pip install -r orchestrator/requirements.txt, and the two files, which tools/get_kokoro.py fetches. Kokoro's
model and its stock voices are under the Apache 2.0 licence. They are not anyone's cloned voice. Only stock voices are
accepted here.

Without --cast, the voices are those chosen in the dashboard (settings/cast.json), else the defaults of templates/voices.json.

This is for projects made by hand. Production jobs do the same in their voice stage, with the same code. It reads
each line's "text" and "speaker" from the timeline.
"""
import argparse, json, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
from orchestrator.providers import ProviderError
from orchestrator.providers.tts import KokoroOnnx, save_line


def chosen_cast():
    """The voice of each character, as voice:speed."""
    cast = {}
    for who, offer in json.loads((ROOT / "templates/voices.json").read_text("utf-8"))["characters"].items():
        voice = next(voice for voice in offer["voices"] if voice["id"] == offer["default"])
        cast[who] = f"{voice['id']}:{voice['speed']}"
    settings = ROOT / "settings/cast.json"
    if settings.exists():
        for who, choice in json.loads(settings.read_text("utf-8"))["characters"].items():
            if "voice" in choice:
                cast[who] = f"{choice['voice']['id']}:{choice['voice'].get('speed', 1)}"
    return cast


def main():
    options = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    options.add_argument("project", type=Path)
    options.add_argument("--model", default=ROOT / "tools/kokoro/kokoro-v1.0.onnx")
    options.add_argument("--voices", default=ROOT / "tools/kokoro/voices-v1.0.bin")
    options.add_argument("--cast", nargs="*", default=[], metavar="SPEAKER=VOICE[:SPEED]")
    options.add_argument("--line", nargs="*", help="only these lines")
    options = options.parse_args()
    cast = chosen_cast() | dict(entry.split("=", 1) for entry in options.cast)
    project = json.loads((options.project / "project.json").read_text("utf-8"))
    path = options.project / project["timeline"]
    timeline = json.loads(path.read_text("utf-8"))
    voices = KokoroOnnx(options.model, options.voices)

    for line in timeline["audio"]["dialogue"]:
        if options.line and line["id"] not in options.line:
            continue
        voice, _, speed = cast[line["speaker"]].partition(":")
        speed = float(speed or 1)
        try:
            line["duration_ms"] = save_line(options.project / "audio", line["id"], line["text"], voices.synthesize(line["text"], voice, speed), voices.name, voice, speed)
        except ProviderError as error:
            sys.exit(str(error))
        line["audio"], line["alignment"] = f"audio/{line['id']}.wav", f"audio/{line['id']}.alignment.json"
        print(f"{line['id']}  {line['duration_ms']:5} ms  {voice}  {line['text']}")
    path.write_text(json.dumps(timeline, indent=2, ensure_ascii=False) + "\n", encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()

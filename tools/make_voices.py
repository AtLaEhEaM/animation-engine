"""Speaks the dialogue of a project with Kokoro and writes the voice files, the word times and the line lengths.

Usage: python tools/make_voices.py <project> --model kokoro-v1.0.onnx --voices voices-v1.0.bin
                                   [--cast balthazar=am_puck:1.0 octopus=bm_george:1.05] [--line line_01 ...]

Needs: pip install kokoro-onnx onnx. The two files come from the release "model-files-v1.0" of
https://github.com/thewh1teagle/kokoro-onnx. Kokoro's model and its stock voices are under the Apache 2.0 licence.
They are not anyone's cloned voice. Only stock voices are accepted here.

Without --cast, the voices are those chosen in the dashboard (settings/cast.json), else the defaults of templates/voices.json.

This is the stand-in for the TTS provider of Phase 7. It reads each line's "text" and "speaker" from the timeline.
Times come from the model itself: it plans how long to hold every sound, and this script reads that plan.
"""
import argparse, hashlib, json, re, sys, wave
from pathlib import Path

import numpy as np
import onnx
from kokoro_onnx import Kokoro

ROOT = Path(__file__).resolve().parent.parent
DURATIONS = "/encoder/Clip_output_0"  # Where the model keeps the length of each sound, in steps of 25 ms.
MARKS = "\u02c8\u02cc\u02d0"  # Stress and length: no sounds of their own.
LEVEL = 0.1  # Average level of the speech, so that all voices are equally loud. -20 dB.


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


def load(model, voices):
    timed = Path(model).with_suffix(".timed.onnx")  # The same model, which also tells its plan. Made once.
    if not timed.exists():
        graph = onnx.load(model)
        graph.graph.node.append(onnx.helper.make_node("Identity", [DURATIONS], ["duration"]))
        graph.graph.output.append(onnx.helper.make_tensor_value_info("duration", onnx.TensorProto.FLOAT, None))
        onnx.save(graph, timed)
    return Kokoro(str(timed), str(voices))


def speak(kokoro, text, voice, speed):
    language = "en-gb" if voice[0] == "b" else "en-us"
    words = text.split()
    phonemes = kokoro.tokenizer.phonemize(text, language).split()
    if len(phonemes) != len(words):  # Some short words were joined, so say each on its own.
        phonemes = ["".join(kokoro.tokenizer.phonemize(word, language).split()) for word in words]
    samples, rate, sounds = kokoro.create_timed(" ".join(phonemes), voice, speed, language, is_phonemes=True)

    spoken = [[]]
    for sound in sounds:
        if sound.phoneme == " ":
            spoken.append([])
        else:
            spoken[-1].append(sound)
    if len(spoken) != len(words):
        sys.exit(f"Cannot tell the words apart in: {text}")
    ms = lambda seconds: round(seconds * 1000)
    timed_words, timed_sounds = [], []
    for word, parts in zip(words, spoken):
        real = [part for part in parts if part.phoneme not in ".,!?;:\"'()\u2014\u2026"]
        timed_words.append({"text": word, "start_ms": ms(real[0].start), "end_ms": max(ms(real[-1].end), ms(real[0].start) + 1)})
        start = None
        for part in real:
            if part.phoneme == "\u02d0":
                timed_sounds[-1]["end_ms"] = ms(part.end)
            elif part.phoneme in MARKS:
                start = part.start if start is None else start
            else:
                timed_sounds.append({"symbol": part.phoneme, "start_ms": ms(part.start if start is None else start), "end_ms": ms(part.end)})
                start = None
    timed_sounds = [sound for sound in timed_sounds if sound["end_ms"] > sound["start_ms"]]

    loud = np.abs(samples) > 0.02
    samples = samples * (LEVEL / np.sqrt(np.mean(samples[loud] ** 2)))
    samples = np.tanh(samples / 0.9) * 0.9  # Rounds off rare peaks.
    return samples, rate, timed_words, timed_sounds


def main():
    options = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    options.add_argument("project", type=Path)
    options.add_argument("--model", required=True)
    options.add_argument("--voices", required=True)
    options.add_argument("--cast", nargs="*", default=[], metavar="SPEAKER=VOICE[:SPEED]")
    options.add_argument("--line", nargs="*", help="only these lines")
    options = options.parse_args()
    cast = chosen_cast() | dict(entry.split("=", 1) for entry in options.cast)
    project = json.loads((options.project / "project.json").read_text("utf-8"))
    path = options.project / project["timeline"]
    timeline = json.loads(path.read_text("utf-8"))
    kokoro = load(options.model, options.voices)

    for line in timeline["audio"]["dialogue"]:
        if options.line and line["id"] not in options.line:
            continue
        voice, _, speed = cast[line["speaker"]].partition(":")
        if not re.fullmatch(r"[a-z]{2}_[a-z]+", voice) or voice not in kokoro.voices:
            sys.exit(f"Kokoro has no stock voice called {voice}")
        samples, rate, words, sounds = speak(kokoro, line["text"], voice, float(speed or 1))
        whole = len(samples) // (rate // 1000) * (rate // 1000)  # So that the length is a whole number of milliseconds.
        data = np.round(samples[:whole] * 32767).astype("<i2").tobytes()
        length = whole * 1000 // rate
        for item in words + sounds:
            item["start_ms"], item["end_ms"] = min(item["start_ms"], length), min(item["end_ms"], length)
        (options.project / line["audio"]).parent.mkdir(parents=True, exist_ok=True)
        with wave.open(str(options.project / line["audio"]), "wb") as out:
            out.setnchannels(1)
            out.setsampwidth(2)
            out.setframerate(rate)
            out.writeframes(data)
        alignment = {
            "schema_version": "1.0", "kind": "alignment", "line_id": line["id"], "audio_sha256": hashlib.sha256(data).hexdigest(), "duration_ms": length,
            "granularity": "word", "method": "provider", "words": words, "phonemes": sounds,
            "voice": {"provider": "kokoro_onnx", "voice_id": voice, "settings": {"speed": float(speed or 1), "license": "Apache-2.0"}}}
        (options.project / line["alignment"]).write_text(json.dumps(alignment, ensure_ascii=False) + "\n", encoding="utf-8", newline="\n")
        line["duration_ms"] = length
        print(f"{line['id']}  {length:5} ms  {voice}  {line['text']}")
    path.write_text(json.dumps(timeline, indent=2, ensure_ascii=False) + "\n", encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()

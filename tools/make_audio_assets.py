"""Makes the music and sound effects of the asset library, and their entries in assets/manifest.json.

Usage: python tools/make_audio_assets.py [--ffmpeg <path>]        (needs: pip install numpy scipy, and FFmpeg)

Everything is computed here from sine waves, saw waves and noise. No recording or sample is used, so the results
are free to use in any video. They are committed, so this is only needed to change them. Approved versions never
change: give a changed sound a new version and file name.
"""
import argparse, hashlib, json, subprocess, wave
from pathlib import Path

import numpy as np
from scipy.signal import butter, sosfilt

ASSETS = Path(__file__).resolve().parent.parent / "assets"
RATE = 48000
random = np.random.default_rng(7)


def band(x, kind, frequency, order=2):
    return sosfilt(butter(order, frequency, kind, fs=RATE, output="sos"), x)


def seconds(length):
    return np.arange(int(length * RATE)) / RATE


def noise(t):
    return random.normal(size=len(t))


def pitch(note):
    return 440 * 2 ** ((note - 69) / 12)


def saw(frequency, t, phase=0.0):
    harmonics = range(1, min(40, int(9000 / frequency) + 1))
    return 0.6 * sum(np.sin(2 * np.pi * k * frequency * t + phase * k) / k for k in harmonics)


# ---- Instruments

def kick():
    t = seconds(0.28)
    sweep = 48 * t + (150 - 48) * 0.028 * (1 - np.exp(-t / 0.028))
    return np.sin(2 * np.pi * sweep) * np.exp(-t / 0.1) + band(noise(t), "high", 2500) * np.exp(-t / 0.004) * 0.25


def snare():
    t = seconds(0.2)
    return np.sin(2 * np.pi * 190 * t) * np.exp(-t / 0.045) * 0.6 + band(noise(t), "band", [1200, 8500]) * np.exp(-t / 0.06) * 0.75


def hat(is_open):
    t = seconds(0.22 if is_open else 0.06)
    return band(noise(t), "high", 7500) * np.exp(-t / (0.07 if is_open else 0.016))


def bass(note, length):
    t = seconds(length)
    raw = saw(pitch(note), t) + 0.5 * np.sin(2 * np.pi * pitch(note) * t)
    pluck = np.exp(-t / (0.07 if note >= 38 else 0.045))
    out = np.tanh((band(raw, "low", 420) * (1 - pluck) + band(raw, "low", 2200) * pluck) * 1.7)
    out *= np.minimum(t / 0.003, 1) * np.exp(-t / (length * 0.9))
    out[-300:] *= np.linspace(1, 0, min(300, len(out)))
    if note >= 38:  # The high notes are slapped.
        out[:900] += band(noise(t[:900]), "high", 2000) * np.exp(-np.arange(900) / 200) * 0.35
    return out


def clavinet(chord, length, wah):
    t = seconds(length + 0.02)
    raw = sum(saw(pitch(note), t, 0.7 * i) for i, note in enumerate(chord))
    return band(raw, "band", [wah * 0.55, wah * 1.7]) * np.minimum(t / 0.002, 1) * np.exp(-t / (length * 0.6))


def brass(chord, length):
    t = seconds(length + 0.07)
    raw = sum(saw(pitch(note) * (1 + detune), t, i) for i, note in enumerate(chord) for detune in (-0.003, 0.003))
    shape = np.minimum(t / 0.018, 1) * np.where(t < length, 1, np.exp(-(t - length) / 0.02))
    bright = np.exp(-(((t - 0.05) / 0.12) ** 2))
    return (band(raw, "low", 1300) * (1 - bright) + band(raw, "low", 4200) * bright) * shape * 0.35


# ---- Music

E9, A13 = (64, 68, 74, 79), (61, 67, 71, 76)
# Sixteenth, note, length in sixteenths. Two bars: E, then A walking back down.
RIFF = [[(0, 28, 2), (3, 28, 1), (4, 40, 1), (6, 31, 2), (8, 33, 1), (10, 28, 1), (11, 38, 1), (12, 40, 2), (14, 35, 1), (15, 34, 1)],
        [(0, 33, 2), (3, 33, 1), (4, 45, 1), (6, 36, 1), (7, 37, 1), (8, 38, 2), (10, 33, 1), (12, 31, 1), (13, 30, 1), (14, 29, 2)]]


def groove():
    """16 bars of funk at 120 beats a minute with swung sixteenths: 32 seconds that repeat without a seam."""
    bars, sixteenth = 16, 0.125
    count = int(bars * 16 * sixteenth * RATE)
    tracks = {name: np.zeros(count) for name in ("drums", "bass", "clavinet", "brass")}

    def play(track, sound, bar, step, gain):
        start = int((bar * 2.0 + step * sixteenth + (sixteenth * 0.17 if step % 2 else 0)) * RATE)
        np.add.at(tracks[track], (start + np.arange(len(sound))) % count, sound * gain)  # Tails go on at the start.

    for bar in range(bars):
        for step in range(16):
            if step in (0, 6, 10) or (step == 15 and bar % 2):
                play("drums", kick(), bar, step, 0.95)
            if step in (4, 12):
                play("drums", snare(), bar, step, 0.75)
            if step in (7, 9):
                play("drums", snare(), bar, step, 0.13)
            play("drums", hat(step == 14), bar, step, 0.30 if step % 4 == 2 else 0.17 if step % 2 == 0 else 0.10)
            if step in (2, 5, 7, 10, 13, 15):
                play("clavinet", clavinet((E9, A13)[bar % 2], 0.06 if step % 2 else 0.1, 1000 + 500 * (step * 5 % 4)), bar, step, 0.5)
        for step, note, length in RIFF[bar % 2]:
            play("bass", bass(note, length * sixteenth * 0.92), bar, step, 0.62)
        for step, chord in {1: [(10, E9), (14, A13)], 3: [(10, E9), (12, A13)]}.get(bar % 4, []):
            play("brass", brass(chord, 0.14), bar, step, 0.42)

    def wide(track, delay):  # A few milliseconds between left and right.
        return np.stack([track, np.roll(track, int(delay * RATE))], 1)

    out = wide(tracks["drums"] * 0.55 + tracks["bass"] * 0.62, 0) + wide(tracks["clavinet"] * 1.05, 0.011) + wide(tracks["brass"] * 0.95, -0.009)
    return out / np.abs(out).max() * 0.6


# ---- Effects

def whoosh():
    t = seconds(0.32)
    way = np.linspace(0, 1, len(t))
    x = noise(t)
    return (band(x, "band", [400, 1500]) * (1 - way) + band(x, "band", [1800, 6000]) * way) * np.sin(np.pi * way) ** 2


def pop():
    t = seconds(0.09)
    return np.sin(2 * np.pi * (420 * t + 5040 * t * t)) * np.minimum(t / 0.002, 1) * np.exp(-t / 0.025)


def thud():
    t = seconds(0.4)
    return np.sin(2 * np.pi * (42 * t + 3 * (1 - np.exp(-t / 0.03)))) * np.exp(-t / 0.12) + band(noise(t), "low", 500) * np.exp(-t / 0.05) * 0.8


def click():
    t = seconds(0.03)
    return band(noise(t), "band", [1500, 5000]) * np.exp(-t / 0.004)


def ding():
    t = seconds(0.7)
    return sum(np.sin(2 * np.pi * 1318 * k * t) * np.exp(-t * k / 0.25) / k for k in (1, 2.01, 3.02))


def buzz():
    t = seconds(0.45)
    return np.tanh(2.5 * (saw(pitch(45), t) + saw(pitch(46), t))) * np.minimum(t / 0.005, 1) * np.minimum((0.45 - t) / 0.03, 1)


def footstep():
    t = seconds(0.12)
    return band(noise(t), "low", 700) * np.exp(-t / 0.02) + np.sin(2 * np.pi * 95 * t) * np.exp(-t / 0.03) * 0.5


def note(step):
    """A wooden bar that is struck, for the bars of a chart. The steps go up a scale that fits the music."""
    t = seconds(0.34)
    low = pitch([64, 66, 68, 71, 73, 76, 78, 80][step - 1])
    return (np.sin(2 * np.pi * low * t) * np.exp(-t / 0.11) + 0.35 * np.sin(2 * np.pi * 3.98 * low * t) * np.exp(-t / 0.03) + 0.12 * np.sin(2 * np.pi * 9.9 * low * t) * np.exp(-t / 0.01)) * np.minimum(t / 0.002, 1)


def ticks():
    """Numbers that count up."""
    t, own = seconds(1.3), np.random.default_rng(11)
    out, one = np.zeros(len(t)), seconds(0.02)
    for i in range(24):
        at = int(i * 0.052 * RATE)
        out[at:at + len(one)] += (np.sin(2 * np.pi * (2100 + 25 * i) * one) + 0.4 * own.normal(size=len(one))) * np.exp(-one / 0.0035) * (0.5 + 0.5 * i / 23)
    return out


def hit():
    """The winner of a chart, or a shock."""
    t = seconds(0.9)
    low = np.sin(2 * np.pi * (46 * t + 4.5 * (1 - np.exp(-t / 0.035)))) * np.exp(-t / 0.2)
    chord = sum(np.sin(2 * np.pi * pitch(key) * t) + 0.4 * np.sin(4 * np.pi * pitch(key) * t) for key in (64, 68, 71, 76)) * np.exp(-t / 0.22) * np.minimum(t / 0.004, 1)
    crack = band(np.random.default_rng(12).normal(size=len(t)), "high", 1800) * np.exp(-t / 0.05)
    return low + 0.17 * chord + 0.25 * crack


EFFECTS = {  # Loudest sample, so that they sit well with voices at 0 dB.
    "whoosh": (whoosh, 0.22), "pop": (pop, 0.32), "thud": (thud, 0.55), "click": (click, 0.30), "ding": (ding, 0.20), "buzz": (buzz, 0.16), "footstep_soft": (footstep, 0.18),
    **{f"note_{step}": (lambda step=step: note(step), 0.26) for step in range(1, 9)}, "ticks": (ticks, 0.14), "hit": (hit, 0.5)}


def write_wav(path, samples):
    samples = samples if samples.ndim == 2 else samples[:, None]
    with wave.open(str(path), "wb") as out:
        out.setnchannels(samples.shape[1])
        out.setsampwidth(2)
        out.setframerate(RATE)
        out.writeframes(np.round(samples * 32767).astype("<i2").tobytes())


def publish(ffmpeg, maker, effects, music):
    """Writes the sounds and their entries in the manifest. `effects` has the samples and tags of each effect, `music` those of each piece."""
    folder, entries = ASSETS / "audio", []
    folder.mkdir(parents=True, exist_ok=True)

    def add(asset_id, kind, file, samples, tags):
        data = (ASSETS / file).read_bytes()
        entries.append({
            "id": asset_id, "version": 1, "type": kind, "category": "audio", "path": file, "sha256": hashlib.sha256(data).hexdigest(),
            "bytes": len(data), "status": "approved", "duration_ms": round(len(samples) * 1000 / RATE), "tags": tags,
            "license": f"Made for this project by tools/{maker}, without samples",
            "source": {"kind": "generated", "provider": maker}})

    for name, (samples, tags) in effects.items():
        write_wav(folder / f"{name}.wav", samples)
        add(f"sfx.{name}", "audio_sfx", f"audio/{name}.wav", samples, tags)
    for name, (samples, tags) in music.items():
        raw = folder / f"{name}.raw.wav"
        write_wav(raw, samples)
        subprocess.run([ffmpeg, "-loglevel", "error", "-y", "-i", str(raw), "-c:a", "libvorbis", "-q:a", "6", "-map_metadata", "-1",
                        "-fflags", "+bitexact", "-flags:a", "+bitexact", str(folder / f"{name}.ogg")], check=True)
        raw.unlink()
        add(f"music.{name}", "audio_music", f"audio/{name}.ogg", samples, tags)

    path = ASSETS / "manifest.json"
    manifest = json.loads(path.read_text("utf-8"))
    made = {entry["id"] for entry in entries}
    manifest["assets"] = [entry for entry in manifest["assets"] if entry["id"] not in made] + entries
    manifest["revision"] += 1
    path.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8", newline="\n")


def main():
    options = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    options.add_argument("--ffmpeg", default="ffmpeg")
    effects = {}
    for name, (make, peak) in EFFECTS.items():
        samples = make()
        effects[name] = (samples / np.abs(samples).max() * peak, ["effect"])
    publish(options.parse_args().ffmpeg, "make_audio_assets.py", effects, {"groove_120": (groove(), ["funk", "upbeat", "120 bpm", "loop"])})


if __name__ == "__main__":
    main()

"""Makes the energetic music and the punchy effects of the asset library, and their entries in assets/manifest.json.

Usage: python tools/make_bop_audio.py [--ffmpeg <path>]        (needs: pip install numpy scipy, and FFmpeg)

As in make_audio_assets.py, everything is computed, so nobody else has rights to it. Two pieces, both in E major so that
every effect with a pitch fits both: bop_125, a bouncy dance track, and club_150, a faster one with a broken beat. They
begin at full strength, because orchestrator/pipeline/sound.py starts them again where the story turns.
Effects are made to be heard on phones: what is low also has overtones, because small speakers play nothing under 150 Hz.
"""
import argparse

import numpy as np
from scipy.signal import fftconvolve

from make_audio_assets import RATE, band, pitch, publish, saw, seconds


def noise(t, seed):
    return np.random.default_rng(seed).normal(size=len(t))


def sweep(frequencies):
    """A sine whose frequency changes: one value for each sample."""
    return np.sin(2 * np.pi * np.cumsum(frequencies) / RATE)


def fade(x, begin=0.001, end=0.008):
    x = x.copy()
    first, last = int(begin * RATE), int(end * RATE)
    x[:first] *= np.linspace(0, 1, first)
    x[-last:] *= np.linspace(1, 0, last)
    return x


def room(x, length, wet, seed=1):
    """The sound in a room. The result is longer by the room's echo."""
    t = seconds(length)
    echo = band(noise(t, seed), "band", [250, 6000]) * np.exp(-t / (length / 5))
    tail = fftconvolve(x, echo / np.sqrt((echo ** 2).sum()))
    tail[:len(x)] += x / wet
    return tail * wet


def join(length, *parts):
    """Sounds one after another or together: (start in seconds, samples, gain)."""
    out = np.zeros(int(length * RATE))
    for start, x, gain in parts:
        at = int(start * RATE)
        x = x[:len(out) - at]
        out[at:at + len(x)] += x * gain
    return out


# ---- Instruments

def kick(hard=1.0):
    t = seconds(0.26)
    body = sweep(54 + 210 * np.exp(-t / 0.02)) * np.exp(-t / 0.085)
    return fade(np.tanh(body * 2.2 * hard) * 0.9 + band(noise(t, 1), "high", 3000) * np.exp(-t / 0.004) * 0.35, 0.0003)


def clap():
    t = seconds(0.24)
    hands = sum(np.where(t >= late, np.exp(-(t - late) / fall), 0) for late, fall in ((0, 0.006), (0.011, 0.006), (0.022, 0.055)))
    return band(noise(t, 2), "band", [900, 7500]) * hands * 0.8


def hat(length, seed):
    t = seconds(length * 4)
    return band(noise(t, seed), "high", 8000) * np.exp(-t / length)


def shaker(seed):
    t = seconds(0.07)
    return band(noise(t, seed), "band", [5000, 11000]) * np.sin(np.pi * np.minimum(t / 0.07, 1)) ** 2


def bass(note, length):
    """Round below, with a short bright beginning that makes it bounce."""
    t = seconds(length)
    f = pitch(note)
    raw = saw(f, t)
    out = band(raw, "low", 380) + 1.3 * band(raw, "low", 2200) * np.exp(-t / 0.06) + 0.35 * np.sin(2 * np.pi * f * t)
    return fade(np.tanh(out * 1.6) * np.exp(-t / (length * 1.1)), 0.002, 0.012)


def glide(note, to, length):
    """A long low note that slides."""
    t = seconds(length)
    way = np.clip((t / length - 0.55) / 0.25, 0, 1)
    low = sweep(pitch(note + (to - note) * way) + 60 * np.exp(-t / 0.02))
    return fade((np.tanh(low * 2.6) + 0.5 * band(np.tanh((low + 0.3) * 9), "band", [180, 1400])) * np.exp(-t / (length * 0.9)), 0.001, 0.02)


def pluck(note, bright=1.0):
    """The hook: something between a marimba and a toy synthesizer."""
    t = seconds(0.42)
    f = pitch(note)
    wood = np.sin(2 * np.pi * f * t + 2.2 * bright * np.exp(-t / 0.03) * np.sin(2 * np.pi * 4 * f * t)) * np.exp(-t / 0.13)
    buzz = band(saw(f, t) + saw(f * 1.006, t, 1), "low", min(5200 * bright, 12000)) * np.exp(-t / 0.07)
    return fade(wood + 0.38 * buzz + 0.25 * np.sin(4 * np.pi * f * t) * np.exp(-t / 0.06), 0.0015, 0.03)


def stab(chord, length):
    """A short chord of a house piano."""
    t = seconds(length + 0.1)
    raw = sum(saw(pitch(n) * (1 + d), t, i) for i, n in enumerate(chord) for d in (-0.004, 0.004))
    shape = np.where(t < length, np.exp(-t / 0.18), np.exp(-length / 0.18) * np.exp(-(t - length) / 0.018))
    return fade((band(raw, "low", 900) + 0.7 * band(raw, "low", 4500) * np.exp(-t / 0.05)) * shape * 0.35, 0.002, 0.01)


def bell(note):
    t = seconds(0.7)
    f = pitch(note)
    return fade(np.sin(2 * np.pi * f * t + 1.6 * np.exp(-t / 0.12) * np.sin(2 * np.pi * 3.5 * f * t)) * np.exp(-t / 0.2), 0.001, 0.05)


def crash():
    t = seconds(1.3)
    return fade(band(noise(t, 9), "high", 4200) * np.exp(-t / 0.33), 0.001, 0.1)


def rise(length):
    t = seconds(length)
    way = t / length
    x = noise(t, 10)
    return fade((band(x, "band", [500, 1800]) * (1 - way) + band(x, "band", [2500, 9000]) * way) * way ** 2, 0.01, 0.004)


# ---- Music

A, B, Gm, Cm = (57, 61, 64, 68), (59, 63, 66, 68), (56, 59, 63, 66), (56, 61, 64, 71)  # A major 7, B 6, G sharp minor 7, C sharp minor 7.
CHORDS, ROOTS = (A, B, Gm, Cm), (33, 35, 32, 37)
# Step (sixteenths) and note. Four bars that ask and answer, with the accents three, three and two apart.
HOOK = [[(0, 76), (3, 78), (6, 80), (10, 76), (12, 73), (14, 76)], [(0, 78), (3, 78), (6, 76), (8, 73), (11, 71), (14, 73)],
        [(0, 83), (3, 80), (6, 78), (10, 80), (12, 78), (14, 76)], [(0, 73), (2, 76), (4, 80), (6, 85), (11, 83), (12, 80), (14, 78)]]
REPLY = [[(0, 80), (2, 80), (4, 78), (6, 76), (11, 73), (12, 76)], [(0, 78), (2, 78), (4, 80), (6, 83), (12, 83), (14, 85)],
         [(0, 83), (3, 83), (6, 80), (8, 78), (11, 80), (14, 78)], [(0, 76), (3, 73), (6, 76), (8, 80), (10, 78), (12, 76), (14, 73)]]


class Tune:
    """A piece that repeats without a seam: what sounds on after the end goes on at the beginning."""

    def __init__(self, bpm, bars, swing):
        self.step, self.bars, self.swing = 15 / bpm, bars, swing
        self.count = round(bars * 16 * self.step * RATE)
        self.tracks, self.kicks = {}, []

    def play(self, track, sound, bar, step, gain=1.0, pan=0.0):
        start = round((bar * 16 + step + (self.swing if step % 2 == 1 else 0)) * self.step * RATE)
        out = self.tracks.setdefault(track, np.zeros((self.count, 2)))
        where = (start + np.arange(len(sound))) % self.count
        for side, share in enumerate((min(1, 1 - pan), min(1, 1 + pan))):
            np.add.at(out[:, side], where, sound * gain * share)
        if track == "kick":
            self.kicks.append(start)

    def pump(self, depth, back):
        """Everything else makes way for the kick, which is what makes dance music breathe."""
        curve = np.ones(self.count)
        t = np.arange(int(back * 4 * RATE)) / RATE
        dip = 1 - depth * np.exp(-((t / back) ** 2))
        for start in self.kicks:
            where = (start + np.arange(len(dip))) % self.count
            curve[where] = np.minimum(curve[where], dip)
        return curve[:, None]

    def mixed(self, levels, pumped, echo, depth=0.6, back=0.11):
        curve, out = self.pump(depth, back), np.zeros((self.count, 2))
        for name, x in self.tracks.items():
            out += x * levels[name] * (curve if name in pumped else 1)
        t = seconds(0.9)
        for side in (0, 1):
            send = sum(self.tracks[name][:, side] * levels[name] * share for name, share in echo.items()) * curve[:, 0]
            tail = band(noise(t, 20 + side), "band", [500, 7000]) * np.exp(-t / 0.2)
            tail = np.concatenate([tail / np.sqrt((tail ** 2).sum()), np.zeros(self.count - len(tail))])
            out[:, side] += np.fft.irfft(np.fft.rfft(send) * np.fft.rfft(tail), self.count)
        # A gentle dip where words are understood, so that the voices stay in front.
        spectrum, f = np.fft.rfft(out, axis=0), np.fft.rfftfreq(self.count, 1 / RATE)
        spectrum *= (1 - 0.32 * np.exp(-(np.log2(np.maximum(f, 1) / 2300) / 0.8) ** 2) )[:, None] * ((f > 28) * (1 + 0.6 * np.clip(np.log2(np.maximum(f, 1) / 400), 0, 1)))[:, None]
        out = np.fft.irfft(spectrum, self.count, axis=0)
        out = np.tanh(out / np.sqrt((out ** 2).mean()) * 0.30)
        return out / np.abs(out).max() * 0.6


def bop():
    """32 bars at 125 beats a minute: hook, answer, a short breath with a build-up, and everything together. 61 seconds."""
    tune = Tune(125, 32, 0.12)
    hats, shakers = [hat(0.012, s) for s in range(30, 34)], [shaker(s) for s in range(40, 44)]
    for bar in range(32):
        part, turn = bar // 8, bar % 4
        breath, build, full = 16 <= bar < 20, 20 <= bar < 24, part in (0, 1, 3)
        if bar % 8 == 0:
            tune.play("top", crash(), bar, 0, 0.5)
        for step in range(16):
            if step % 4 == 0 and not breath and not (bar == 23 and step >= 8) or full and turn == 3 and step == 14:
                tune.play("kick", kick(), bar, step)
            if step in (4, 12) and not (bar == 23 and step >= 8):
                tune.play("clap", clap(), bar, step, 0.6 if breath else 1.0)
            if full and turn == 3 and step in (13, 15):
                tune.play("clap", clap(), bar, step, 0.4)
            if step % 4 == 2:
                tune.play("top", hat(0.055, 34), bar, step, 0.55)
            tune.play("top", hats[step % 4], bar, step, (0.32, 0.14, 0.2, 0.18)[step % 4], 0.25)
            if full or build:
                tune.play("top", shakers[step % 4], bar, step, (0.2, 0.32, 0.5, 0.32)[step % 4], -0.35)
        if build:  # Claps that come faster and faster.
            every = (4, 4, 2, 1)[bar - 20]
            for step in range(0, 16 if bar < 23 else 12, every):
                tune.play("clap", clap(), bar, step, 0.25 + 0.5 * (bar - 20 + step / 16) / 4)
        if bar == 22:
            tune.play("top", rise(28 * tune.step), bar, 0, 0.7)
        root = ROOTS[turn]
        for step, up, length in ((0, 0, 2.4), (3, 0, 1.5), (6, 12, 1.5), (8, 0, 1.5), (10, 12, 1), (11, 0, 1.6), (14, 12, 1.5)):
            if not breath and not (bar == 23 and step >= 8):
                tune.play("bass", bass(root + up, length * tune.step), bar, step, 0.8 if up else 1.0)
        chops = (0, 3, 6, 10, 14) if part in (1, 3) else (2, 6, 10, 14) if not breath else (0, 6)
        for step in chops:
            tune.play("chords", stab(CHORDS[turn], tune.step * (1.1 if not breath else 3)), bar, step, 0.9 if step % 4 == 2 else 1.0, 0.15)
        if not build:
            lead = HOOK if part == 0 or breath else REPLY if part == 1 else (HOOK if bar < 28 else REPLY)
            for i, (step, note) in enumerate(lead[turn]):
                tune.play("lead", pluck(note, 0.6 if breath else 1.0), bar, step, 1.0 if step % 8 == 0 else 0.85, 0.18 * (-1) ** i)
                if part == 3:
                    tune.play("bells", bell(note + 12), bar, step, 0.5, -0.4 * (-1) ** i)
        else:  # One note again and again pulls towards the drop.
            for step in range(0, 16 if bar < 23 else 9, 2):
                tune.play("lead", pluck((76, 78, 80, 83)[bar - 20], 0.7 + 0.1 * (bar - 20)), bar, step, 0.75)
    return tune.mixed({"kick": 0.80, "clap": 0.55, "top": 0.36, "bass": 0.36, "chords": 0.62, "lead": 0.62, "bells": 0.24},
                      {"bass", "chords", "lead", "top"}, {"lead": 0.22, "clap": 0.10, "chords": 0.12, **({"bells": 0.3})})


def club():
    """32 bars at 150 beats a minute with the broken kick of club music, sliding bass and bells. 51 seconds."""
    tune = Tune(150, 32, 0.0)
    hats = [hat(0.010, s) for s in range(50, 54)]
    for bar in range(32):
        part, turn = bar // 8, bar % 4
        thin, gap = 16 <= bar < 20, bar == 23
        if bar % 8 == 0:
            tune.play("top", crash(), bar, 0, 0.5)
        for step in (0, 4, 8, 11, 14):
            if not thin and not (gap and step >= 8):
                tune.play("kick", kick(1.3), bar, step)
        for step in range(16):
            if step in (4, 12) and not (gap and step > 8):
                tune.play("clap", clap(), bar, step)
            if step % 2 == 0 or bar % 2 and step > 11:
                tune.play("top", hats[step % 4], bar, step, 0.5 if step % 4 == 2 else 0.3, 0.2 * (-1) ** (step // 2))
            if part in (1, 3) and step % 4 == 2:
                tune.play("top", hat(0.05, 55), bar, step, 0.5)
            if 20 <= bar < 24 and step % (4, 2, 2, 1)[bar - 20] == 0 and not (gap and step >= 10):
                tune.play("clap", clap(), bar, step, 0.2 + 0.4 * (bar - 20 + step / 16) / 4)
        if bar == 22:
            tune.play("top", rise(26 * tune.step), bar, 0, 0.7)
        root = ROOTS[turn]
        if not gap:
            tune.play("bass", glide(root, root + (12 if turn == 1 else -5 if turn == 3 else 0), 7.5 * tune.step), bar, 0)
            tune.play("bass", glide(root, root, 2.6 * tune.step), bar, 8, 0.9)
            tune.play("bass", glide(root + 12, root, 4.5 * tune.step), bar, 11, 0.8)
        for step in (3, 6, 11, 14) if not thin else (0, 6, 12):
            tune.play("chords", stab([n + 12 for n in CHORDS[turn]], tune.step * 1.2), bar, step, 0.8, 0.2)
        lead = (HOOK, REPLY, HOOK, REPLY)[part]
        for i, (step, note) in enumerate(lead[turn]):
            if gap and step > 8:
                continue
            tune.play("bells", bell(note), bar, step, 1.0, 0.25 * (-1) ** i)
            if part in (1, 3):
                tune.play("lead", pluck(note + 12, 0.8), bar, step, 0.7, -0.25 * (-1) ** i)
    return tune.mixed({"kick": 0.74, "clap": 0.58, "top": 0.36, "bass": 0.34, "chords": 0.52, "lead": 0.40, "bells": 0.56},
                      {"bass", "chords", "bells", "lead", "top"}, {"bells": 0.3, "lead": 0.25, "clap": 0.10, "chords": 0.12}, 0.65, 0.09)


# ---- Effects

def boom():
    """The deep, blown-out hit of a shock, with a long tail."""
    t = seconds(1.1)
    low = np.tanh(sweep(41 + 70 * np.exp(-t / 0.06)) * np.exp(-t / 0.33) * 5) * np.minimum(1, np.exp(-(t - 0.25) / 0.2))
    growl = band(np.tanh((sweep(82 + 140 * np.exp(-t / 0.06)) + 0.25) * 12), "band", [160, 2200]) * np.exp(-t / 0.22)
    knock = band(noise(t, 3), "band", [150, 1800]) * np.exp(-t / 0.03)
    return fade(room(0.6 * low + 0.9 * growl + 0.7 * knock, 0.9, 0.35)[:int(1.6 * RATE)], 0.0005, 0.35)


def bam():
    """Short and dry, for a word that hits: kick, clap and a chord at once."""
    chord = stab((64, 68, 71, 76), 0.07)
    return fade(join(0.36, (0, kick(1.6), 0.8), (0, clap(), 0.8), (0, chord, 0.8)), 0.0005, 0.06)


def slam():
    """Something heavy lands."""
    t = seconds(0.55)
    body = np.tanh(sweep(58 + 170 * np.exp(-t / 0.022)) * np.exp(-t / 0.12) * 4)
    crunch = np.tanh(band(noise(t, 4), "band", [200, 3200]) * np.exp(-t / 0.045) * 2)
    return fade(0.8 * body + 0.9 * crunch, 0.0003, 0.1)


def blast():
    t = seconds(1.2)
    fire = np.tanh(band(noise(t, 5), "low", 2600) * np.exp(-t / 0.22) * 5) * np.exp(-t / 0.3)
    low = np.tanh(sweep(38 + 120 * np.exp(-t / 0.05)) * np.exp(-t / 0.3) * 4)
    crack = band(noise(t, 6), "high", 2500) * np.exp(-t / 0.02)
    return fade(0.6 * low + 0.9 * band(fire, "high", 200) + 0.6 * crack, 0.0003, 0.3)


def bonk():
    """A hollow knock on the head."""
    t = seconds(0.26)
    f = 330 + 260 * np.exp(-t / 0.012)
    return fade(sweep(f) * np.exp(-t / 0.05) + 0.5 * sweep(f * 2.42) * np.exp(-t / 0.025) + 0.3 * sweep(f * 0.5) * np.exp(-t / 0.07), 0.0005, 0.03)


def slap():
    """A hand on a forehead."""
    t = seconds(0.16)
    return fade(band(noise(t, 18), "band", [600, 5500]) * np.exp(-t / 0.014) + 0.6 * sweep(180 + 200 * np.exp(-t / 0.01)) * np.exp(-t / 0.03), 0.0003, 0.03)


def boing():
    t = seconds(0.6)
    f = 150 + 170 * t / 0.6 + 60 * np.exp(-t / 0.25) * np.sin(2 * np.pi * 15 * t)
    phase = 2 * np.pi * np.cumsum(f) / RATE
    return fade((np.sin(phase) + 0.6 * np.sin(2 * phase) + 0.4 * np.sin(3 * phase) + 0.2 * np.sin(5 * phase)) * np.exp(-t / 0.2), 0.002, 0.08)


def pop(step):
    """A wet, round pop. Several in a row climb the scale of the music."""
    t = seconds(0.15)
    f = pitch((64, 68, 71, 73, 76)[step - 1])
    return fade(sweep(f * (0.55 + 1.25 * np.minimum(t / 0.05, 1) ** 1.5)) * np.exp(-t / 0.035) + 0.5 * band(noise(t, 7), "band", [1500, 6000]) * np.exp(-t / 0.003), 0.0008, 0.02)


def plop():
    t = seconds(0.14)
    return fade(sweep(210 + 520 * (t / 0.14) ** 2) * np.exp(-t / 0.04), 0.001, 0.03)


def swish(way):
    """Fast air: quick to its loudest point, and gone."""
    t = seconds(0.26)
    share, x = t / 0.26, noise(t, 8 + way)
    low, high = band(x, "band", [500, 1800]), band(x, "band", [2200, 9000])
    peak = 0.62 if way == 1 else 0.38
    loud = np.exp(-((share - peak) / 0.17) ** 2)
    return fade((low * (1 - share) + high * share if way == 1 else high * (1 - share) + low * share) * loud, 0.01, 0.02)


def stretch(up):
    """Rubber that swells, or lets its air out."""
    t = seconds(0.52)
    share = t / 0.52
    f = 190 * 2 ** (1.7 * (share if up else 1 - share)) * (1 + 0.035 * np.sin(2 * np.pi * 23 * t))
    phase = 2 * np.pi * np.cumsum(f) / RATE
    return fade((np.sin(phase) + 0.5 * np.sin(2 * phase) + 0.3 * np.sin(3 * phase)) * np.sin(np.pi * np.minimum(share * 1.1, 1)) ** 0.7, 0.01, 0.05)


def rattle():
    """Eight knocks, as many as a thing has swings when it shakes."""
    t = seconds(0.08)
    knocks = [fade(np.sin(2 * np.pi * f * t) * np.exp(-t / 0.014) + 0.6 * band(noise(t, 60 + i), "band", [1200, 5000]) * np.exp(-t / 0.008), 0.0005, 0.01) for i, f in enumerate((420, 520) * 4)]
    return join(0.68, *((i * 0.08, knock, 1 - 0.07 * i) for i, knock in enumerate(knocks)))


def clang():
    """Metal lands."""
    t = seconds(0.6)
    tones = sum(np.sin(2 * np.pi * f * t + i) * np.exp(-t / fall) for i, (f, fall) in enumerate(((410, 0.16), (693, 0.13), (1127, 0.11), (1846, 0.08), (2690, 0.05), (4210, 0.03))))
    return fade(0.45 * tones + 0.6 * band(noise(t, 15), "band", [800, 7000]) * np.exp(-t / 0.008) + 0.7 * np.tanh(sweep(70 + 150 * np.exp(-t / 0.02)) * np.exp(-t / 0.07) * 3), 0.0003, 0.12)


def splash():
    t = seconds(0.6)
    water = band(noise(t, 16), "band", [500, 5500]) * np.minimum(t / 0.02, 1) * np.exp(-t / 0.13)
    drops = [(0.10 + 0.07 * i, plop(), 0.5 - 0.07 * i) for i in range(5)]
    return fade(join(0.6, (0, water, 1.0), (0, plop(), 0.8), *drops), 0.001, 0.12)


def flap():
    """Paper."""
    t = seconds(0.24)
    return fade(band(noise(t, 17), "band", [1400, 7500]) * (0.35 + 0.65 * np.sin(2 * np.pi * 21 * t) ** 2) * np.exp(-t / 0.08), 0.002, 0.04)


def cash():
    """A coin: two rings, one right after the other."""
    return join(0.6, (0, bell(95), 0.7), (0.06, bell(100), 1.0), (0.004, clap(), 0.12)) * np.linspace(1, 0.1, int(0.6 * RATE))


def poof():
    t = seconds(0.32)
    return fade(band(noise(t, 11), "band", [350, 3500]) * np.minimum(t / 0.012, 1) * np.exp(-t / 0.07) + 0.5 * sweep(480 * np.exp(-t / 0.09) + 90) * np.exp(-t / 0.06), 0.002, 0.05)


def square(note, length):
    t = seconds(length)
    return fade(band(np.tanh(6 * np.sin(2 * np.pi * pitch(note) * t)), "low", 3800), 0.003, 0.02)


def wrong():
    """Two low notes of a game that says no."""
    return join(0.42, (0, square(64, 0.12) + 0.7 * square(58, 0.12), 1.0), (0.15, square(61, 0.25) + 0.7 * square(55, 0.25), 1.0))


def right():
    """Two high notes of a game that says yes."""
    return join(0.55, (0, bell(83) + 0.25 * square(71, 0.7) * np.exp(-seconds(0.7) / 0.05), 0.8), (0.085, bell(88) + 0.25 * square(76, 0.7) * np.exp(-seconds(0.7) / 0.08), 1.0)) * np.linspace(1, 0.3, int(0.55 * RATE))


def scratch():
    """A needle that is pulled over a record: forward, and back."""
    t = seconds(0.42)
    speed = np.where(t < 0.13, np.sin(np.pi * t / 0.13), np.where(t < 0.36, 0.8 * np.sin(np.pi * (t - 0.13) / 0.23), 0))
    phase = np.cumsum(260 + 1500 * speed) / RATE
    tone = 2 * (phase % 1) - 1 + 0.6 * (2 * ((phase * 1.5) % 1) - 1)
    return fade((band(tone, "band", [500, 4800]) + 0.7 * band(noise(t, 12), "band", [900, 6000])) * speed ** 0.7, 0.003, 0.03)


def powerdown():
    """The world runs out of power."""
    t = seconds(0.75)
    f = 420 * (1 - t / 0.8) ** 1.8 + 30
    phase = np.cumsum(f) / RATE
    return fade(band(sum(2 * ((phase * k) % 1) - 1 for k in (1, 1.26, 1.5)), "low", 2400) * (1 - t / 0.8) ** 0.5, 0.004, 0.08)


def riser():
    """Leads to what comes at its end."""
    t = seconds(0.96)
    share = t / 0.96
    return fade(rise(0.96) + 0.22 * sweep(330 * 2 ** (2 * share ** 1.5)) * share ** 2 * (0.6 + 0.4 * np.sign(np.sin(2 * np.pi * (6 + 14 * share) * t))), 0.01, 0.006)


def count(level):
    """Fourteen blips, as many as the counter has steps, and higher each time that it gets worse."""
    t, base = seconds(0.045), 71 + 3 * level
    blips = [fade((np.sin(2 * np.pi * pitch(base + i * 0.9) * t) + 0.3 * np.sin(4 * np.pi * pitch(base + i * 0.9) * t)) * np.exp(-t / 0.012), 0.0008, 0.005) for i in range(14)]
    return join(1.1, *((i * 0.062, blip, 0.5 + 0.03 * i) for i, blip in enumerate(blips)), (13 * 0.062, bell(base + 12), 0.6)) * np.concatenate([np.ones(int(0.9 * RATE)), np.linspace(1, 0, int(1.1 * RATE) - int(0.9 * RATE))])


def typing():
    t, own = seconds(0.05), np.random.default_rng(13)
    keys, now = [], 0.0
    while now < 0.62:
        tone = own.uniform(1500, 2600)
        keys.append((now, fade(band(own.normal(size=len(t)), "band", [tone, tone * 2.4]) * np.exp(-t / 0.006) + 0.5 * np.sin(2 * np.pi * 190 * t) * np.exp(-t / 0.01), 0.0005, 0.008), own.uniform(0.6, 1)))
        now += own.uniform(0.055, 0.10)
    return join(0.72, *keys)


def tap():
    t = seconds(0.07)
    return fade(np.sin(2 * np.pi * pitch(83) * t) * np.exp(-t / 0.012) + 0.4 * band(noise(t, 14), "band", [2500, 8000]) * np.exp(-t / 0.003), 0.0005, 0.01)


def sting():
    """The last chord of a video."""
    parts = [(0, kick(1.4), 1.0), (0, clap(), 0.5), (0, crash(), 0.22), (0, bass(40, 0.5), 0.6)]
    parts += [(0, stab((64, 68, 71, 76, 80), 0.32), 0.8), (0, bell(88), 0.35), (0, bell(76), 0.4)]
    return fade(join(0.85, *parts), 0.0005, 0.25)


EFFECTS = {  # Loudest sample.
    "boom": (boom, 0.85, "shock"), "bam": (bam, 0.55, "strong word"), "slam": (slam, 0.62, "lands"), "blast": (blast, 0.70, "explodes"), "bonk": (bonk, 0.42, "knock"), "slap": (slap, 0.45, "hand on a forehead"), "boing": (boing, 0.34, "jumps"),
    **{f"pop_{step}": (lambda step=step: pop(step), 0.40, "appears") for step in range(1, 6)}, "plop": (plop, 0.36, "goes in"), "swish_1": (lambda: swish(1), 0.42, "comes"), "swish_2": (lambda: swish(2), 0.42, "goes"),
    "inflate": (lambda: stretch(True), 0.26, "grows"), "deflate": (lambda: stretch(False), 0.26, "shrinks"), "rattle": (rattle, 0.42, "shakes"), "clang": (clang, 0.42, "metal lands"), "splash": (splash, 0.34, "water"), "flap": (flap, 0.45, "paper"), "cash": (cash, 0.26, "money"), "poof": (poof, 0.36, "disappears"), "wrong": (wrong, 0.26, "wrong"), "right": (right, 0.30, "right"),
    "scratch": (scratch, 0.36, "music stops"), "powerdown": (powerdown, 0.30, "disaster"), "riser": (riser, 0.30, "before a turn"), **{f"count_{level}": (lambda level=level: count(level), 0.22, "counts") for level in range(1, 5)},
    "typing": (typing, 0.45, "types"), "tap": (tap, 0.34, "changes"), "sting": (sting, 0.60, "the end")}


def main():
    options = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    options.add_argument("--ffmpeg", default="ffmpeg")
    effects = {}
    for name, (make, peak, when) in EFFECTS.items():
        samples = make()
        effects[name] = (samples / np.abs(samples).max() * peak, ["effect", "punchy", when])
    publish(options.parse_args().ffmpeg, "make_bop_audio.py", effects,
            {"bop_125": (bop(), ["dance", "bouncy", "energetic", "125 bpm", "loop"]), "club_150": (club(), ["club", "fast", "energetic", "150 bpm", "loop"])})


if __name__ == "__main__":
    main()

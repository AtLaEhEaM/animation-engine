"""Finds when each word of a recording is said, by comparing it with another recording of the same text whose times
are known. The expressive voices do not tell their word times, but Kokoro does, so it says every line too.

Both are cut into frames of 10 ms, and dynamic time warping finds the frames that sound alike, in order.
"""
import numpy as np

HOP = 0.01    # Seconds.
BANDS = 26
QUIET = 0.03  # Of the loudest frames: below this nothing is said.


def frames(samples, rate):
    """Log energies in bands that are spaced as the ear hears them, and the loudness of each frame."""
    size, hop = int(0.025 * rate), int(HOP * rate)
    samples = np.asarray(samples, dtype=np.float64)
    count = max(1, 1 + (len(samples) - size) // hop)
    samples = np.pad(samples, (0, max(0, size + (count - 1) * hop - len(samples))))
    cut = samples[np.arange(size)[None, :] + hop * np.arange(count)[:, None]] * np.hanning(size)
    power = np.abs(np.fft.rfft(cut, 1024 if rate <= 24000 else 2048)) ** 2
    mel = lambda f: 2595 * np.log10(1 + f / 700)
    edges = 700 * (10 ** (np.linspace(mel(80), mel(7600), BANDS + 2) / 2595) - 1)
    at = np.fft.rfftfreq(2 * (power.shape[1] - 1), 1 / rate)
    bank = np.array([np.clip(np.minimum((at - low) / (middle - low), (high - at) / (high - middle)), 0, None) for low, middle, high in zip(edges, edges[1:], edges[2:])])
    return np.log(power @ bank.T + 1e-7), np.sqrt((cut ** 2).mean(axis=1))


def features(bands, loud):
    """What two voices have in common: the shape of the spectrum, how it changes, and where it is quiet."""
    said = loud > QUIET * np.percentile(loud, 98)
    base = bands[said] if said.any() else bands
    shape = np.clip((bands - base.mean(axis=0)) / (base.std(axis=0) + 1e-6), -3, 3)
    turn = np.cos(np.pi / BANDS * (np.arange(BANDS) + 0.5)[None, :] * np.arange(13)[:, None])  # Without the pitch.
    smooth = shape @ turn.T / BANDS
    change = np.gradient(smooth, axis=0) * 3 if len(smooth) > 1 else smooth * 0
    return np.hstack([smooth, change, said[:, None] * 1.2])


def path(one, other):
    """For each frame of `one`, the frame of `other` that belongs to it."""
    cost = np.sqrt(np.maximum(0, (one ** 2).sum(1)[:, None] + (other ** 2).sum(1)[None, :] - 2 * one @ other.T))
    rows, columns = cost.shape
    total = np.full((rows + 1, columns + 1), np.inf)
    total[0, 0] = 0
    # One diagonal at a time, because its cells do not depend on each other. Standing still costs a little.
    for d in range(2, rows + columns + 1):
        i = np.arange(max(1, d - columns), min(rows, d - 1) + 1)
        j = d - i
        c = cost[i - 1, j - 1]
        total[i, j] = np.minimum(total[i - 1, j - 1] + 1.6 * c, np.minimum(total[i - 1, j], total[i, j - 1]) + c + 0.05)
    i, j, found = rows, columns, [[] for _ in range(rows)]
    while i > 0 and j > 0:
        found[i - 1].append(j - 1)
        c = cost[i - 1, j - 1]
        steps = (total[i - 1, j - 1] + 1.6 * c, total[i - 1, j] + c + 0.05, total[i, j - 1] + c + 0.05)
        step = int(np.argmin(steps))
        i, j = (i - 1, j - 1) if step == 0 else (i - 1, j) if step == 1 else (i, j - 1)
    out, last = [], 0
    for each in found:
        last = float(np.mean(each)) if each else last
        out.append(last)
    return np.maximum.accumulate(np.array(out))


def aligned(known, known_rate, items, samples, rate):
    """`items` have start_ms and end_ms in the recording `known`. Returns copies with the times in `samples`."""
    match = path(features(*frames(known, known_rate)), features(*frames(samples, rate)))
    length = round(len(samples) * 1000 / rate)
    place = lambda ms: float(np.interp(ms / 1000 / HOP, np.arange(len(match)), match)) * HOP * 1000
    out, last = [], 0
    for item in items:
        start = max(last, min(length - 1, round(place(item["start_ms"]))))
        end = max(start + 1, min(length, round(place(item["end_ms"]))))
        out.append({**item, "start_ms": start, "end_ms": end})
        last = end
    return out

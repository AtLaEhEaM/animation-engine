"""When everything is said. The recordings decide; cuts then follow the beat of the music."""
from typing import NamedTuple

from ..kinds import DEFAULT_LENGTH

MUSIC = "music.bop_125"
BEAT = {"music.groove_120": 500, "music.bop_125": 480, "music.club_150": 400}[MUSIC]  # In ms.
GRID = BEAT // 2
LEAD_IN, TAIL = GRID, 1000
SHORTEST, LONGEST = 40000, 75000  # Of a video of the usual length. A script of 160 words takes about 70 seconds.
WORDS_PER_SECOND = 2.35  # Of the stock voices, with the pauses between lines.


class Size(NamedTuple):
    """What a wished length allows: milliseconds, words, and how many words the writer is asked for."""
    shortest: int
    longest: int
    least: int
    most: int
    asked: str
    spoken: str


def size(target=DEFAULT_LENGTH):
    """Models overshoot, so they are asked for a little less than what fits. The length of the recording decides."""
    if target == DEFAULT_LENGTH:
        return Size(SHORTEST, LONGEST, 100, 160, "110 to 150", "about a minute")
    seconds = target / 1000
    words = lambda rate: round(seconds * rate)
    return Size(round(target * 0.75), round(target * 1.3), words(1.8), words(2.8), f"{words(2.0)} to {words(2.5)}", f"about {seconds:.0f} seconds" if seconds < 100 else f"about {seconds / 60:.2g} minutes")


def of(document):
    """The same for a brief or a storyboard."""
    return size(document.get("target_duration_ms", DEFAULT_LENGTH))


def plan(lengths, longest=LONGEST, shortest=SHORTEST):
    """Start of each line and the length of the video, in ms. Lines start on half beats, with a breath between them.
    A speech that is a little short gets longer breaths. Returns None and a reason if it cannot fit."""
    for extra in range(0, 5):
        starts, now = [], LEAD_IN
        for length in lengths:
            starts.append(now)
            now = -(-(now + length + 90) // GRID) * GRID + extra * GRID // 2 * (len(starts) % 2 + 1)
            now = -(-now // GRID) * GRID
        end = -(-(starts[-1] + lengths[-1] + TAIL) // BEAT) * BEAT
        if end >= shortest:
            break
    if end > longest:
        return None, f"It takes {end / 1000:.1f} seconds when spoken, but may take {longest / 1000:.0f} at most. Take out about {round((end - longest + 3000) / 1000 * WORDS_PER_SECOND)} words."
    if end < shortest:
        return None, f"It takes only {end / 1000:.1f} seconds when spoken, but has to take at least {shortest / 1000:.0f}. Add about {round((shortest - end + 5000) / 1000 * WORDS_PER_SECOND)} words to the explanation."
    return (starts, end), None

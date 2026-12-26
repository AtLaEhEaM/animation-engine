"""When everything is said. The recordings decide; cuts then follow the beat of the music."""
MUSIC = "music.bop_125"
BEAT = {"music.groove_120": 500, "music.bop_125": 480, "music.club_150": 400}[MUSIC]  # In ms.
GRID = BEAT // 2
LEAD_IN, TAIL = GRID, 1000
SHORTEST, LONGEST = 40000, 75000  # A script of 160 words takes about 70 seconds.


def plan(lengths, longest=LONGEST):
    """Start of each line and the length of the video, in ms. Lines start on half beats, with a breath between them.
    A speech that is a little short gets longer breaths. Returns None and a reason if it cannot fit."""
    for extra in range(0, 5):
        starts, now = [], LEAD_IN
        for length in lengths:
            starts.append(now)
            now = -(-(now + length + 90) // GRID) * GRID + extra * GRID // 2 * (len(starts) % 2 + 1)
            now = -(-now // GRID) * GRID
        end = -(-(starts[-1] + lengths[-1] + TAIL) // BEAT) * BEAT
        if end >= SHORTEST:
            break
    if end > longest:
        return None, f"It takes {end / 1000:.1f} seconds when spoken, but may take {longest / 1000:.0f} at most. Take out about {round((end - longest + 3000) / 1000 * 2.35)} words."
    if end < SHORTEST:
        return None, f"It takes only {end / 1000:.1f} seconds when spoken, but has to take at least {SHORTEST / 1000:.0f}. Add about {round((SHORTEST - end + 5000) / 1000 * 2.35)} words to the explanation."
    return (starts, end), None

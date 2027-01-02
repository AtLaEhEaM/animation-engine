"""Moves of the characters that are made of several clips: joints that turn, a body that stretches, limbs that wave.

A move has a wind-up, an accent and a way back. `apex` is when the accent comes, so that it can fall on a word.
Angles are in degrees and clockwise while the character faces right; the engine mirrors them when it faces left.
Joint clips lie over what else the character does and let go by themselves at their end.
"""
import math

SHOULDER = {"left": (58, -146), "right": (-50, -146)}  # From the hips, as in templates/characters/balthazar.json.
HIPS, UPPER, LOWER = 279, 96, 92


def reach(side, x, y, bend=1):
    """The angles of upper arm and forearm that bring Balthazar's hand to a point measured from his feet, in front of him and up being x > 0 and y < 0."""
    dx, dy = x - SHOULDER[side][0], y + HIPS - SHOULDER[side][1]
    far = max(20.0, min(UPPER + LOWER - 1.0, math.hypot(dx, dy)))
    way = math.degrees(math.atan2(-dx, dy))
    corner = lambda a, b, c: math.degrees(math.acos(max(-1.0, min(1.0, (a * a + b * b - c * c) / (2 * a * b)))))
    upper = way + bend * corner(UPPER, far, LOWER)
    return round(upper, 1), round(bend * (corner(UPPER, LOWER, far) - 180), 1)


def keys(*steps):
    """(ms, value) or (ms, value, easing to the next)."""
    return [{"offset_ms": ms, "value": list(value) if isinstance(value, tuple) else value, "easing": easing[0] if easing else "ease_in_out"} for ms, value, *easing in steps]


def settled(steps):
    """An arm that arrives somewhere to stay swings a little too far first, and the hand, which comes last, a little farther."""
    out = list(steps[:1])
    for before, here, after in zip(steps, steps[1:], [*steps[2:], None]):
        out.append(here)
        if after and after[1:] == here[1:] and after[0] - here[0] > 420 and abs(here[1] - before[1]) > 30:
            too_far = [round(now + share * max(-most, min(most, now - was)), 1) for was, now, share, most in zip(before[1:], here[1:], (0.06, 0.1, 1), (110, 90, 0))]
            push = math.copysign(13, here[1] - before[1])
            out[-1] = (here[0], too_far[0], too_far[1], here[3] - push * 0.3)
            out += [(here[0] + 130, here[1], here[2], here[3] + push), (here[0] + 290, *here[1:])]
    return out


def arm(side, *steps):
    """(ms, upper arm, forearm, hand) for one arm. On a long way the elbow folds and leads, as in swing() in the engine's pose.cpp."""
    path, steps = [], settled(steps)
    for here, there in zip(steps, steps[1:]):
        far = max(0.0, min(1.0, (abs(there[1] - here[1]) - 30) / 90))
        if not far:
            path.append(here)
            continue
        fold = math.copysign(42 * far, max(here, there, key=lambda step: abs(step[1]))[2])
        half = [(a + b) / 2 for a, b in zip(here, there)]
        path += [(*here, "ease_in"), (round(half[0]), round(half[1], 1), round(half[2] + fold, 1), round(half[3] - math.copysign(24 * far, there[1] - here[1]), 1), "ease_out")]
    return {f"#{part}_{side}": keys(*((step[0], step[1 + i], *step[4:]) for step in [*path, steps[-1]])) for i, part in enumerate(("upper_arm", "forearm", "hand"))}


FACE_R = (*reach("right", 34, -474), 12)
# Both hands at the sides of his head. A raised arm has its elbow on the outside: bend is 1 for the left one and -1 for the right one.
HEAD_L, HEAD_R = (*reach("left", 104, -540), 0), (*reach("right", -98, -536, -1), 0)
GRIP_L, GRIP_R = (*reach("left", 104, -522), 0), (*reach("right", -108, -514, -1), 0)
CHEST = (*reach("right", 20, -372), 14)
UP_L, UP_R, REST_L, REST_R = (-146, -16, 0), (146, 16, 0), (-8, -10, 0), (6, -8, 0)
# The gesture below an arm's joints makes room for it: what he holds is put away. It ends FADE before the move, so that nothing of it is seen.
FADE = 350
LIMP = [("gesture", {"arm": "both", "hand": "relaxed"})]
BOTH, ONE, FIST = [("gesture", {"arm": "both", "hand": "open"})], [("gesture", {"arm": "right", "hand": "open"})], [("gesture", {"arm": "right", "hand": "fist"})]

MOVES = {
    "balthazar": {
        # A hand falls over the face, and the head sinks into it.
        "facepalm": {"ms": 1700, "apex": 380, "with": ONE, "clips": {**arm("right", (0, *REST_R), (170, 40, -30, 0), (380, *FACE_R), (1400, *FACE_R), (1700, *REST_R)),
                     "#head": keys((0, 0), (170, -9), (400, 17), (700, 13), (950, 17), (1200, 13), (1500, 15), (1700, 0)), "#torso": keys((0, 0), (170, -4), (420, 7), (1500, 7), (1700, 0))}},
        "hands_on_head": {"ms": 1500, "apex": 300, "with": BOTH, "clips": {**arm("left", (0, *REST_L), (300, *HEAD_L), (1180, *HEAD_L), (1500, *REST_L)), **arm("right", (0, *REST_R), (300, *HEAD_R), (1180, *HEAD_R), (1500, *REST_R)),
                          "#torso": keys((0, 0), (120, 5), (320, -8), *((450 + 110 * i, -8 + 2.2 * (-1) ** i) for i in range(8)), (1500, 0)), "scale": keys((0, (1, 1)), (120, (1.04, 0.95)), (320, (0.97, 1.04)), (1330, (0.97, 1.04)), (1500, (1, 1)))}},
        "throw_hands": {"ms": 1100, "apex": 330, "with": BOTH, "clips": {**arm("left", (0, *REST_L), (150, 14, -30, 0), (330, *UP_L), (520, -128, -30, 0), (680, *UP_L), (820, -130, -20, 0), (1100, *REST_L)),
                        **arm("right", (0, *REST_R), (150, 16, -16, 0), (330, *UP_R), (520, 128, 30, 0), (680, *UP_R), (820, 130, 20, 0), (1100, *REST_R)),
                        "scale": keys((0, (1, 1)), (150, (1.06, 0.92)), (330, (0.95, 1.07)), (520, (1, 1)), (1100, (1, 1))), "#head": keys((0, 0), (150, 8), (330, -12), (900, -9), (1100, 0))}},
        # All air goes out of him.
        "slump": {"ms": 1700, "apex": 520, "with": LIMP, "clips": {**arm("left", (0, *REST_L), (180, -20, -20, 0), (520, -20, -2, 0), (760, -10, -4, 0), (1450, -14, -3, 0), (1700, *REST_L)), **arm("right", (0, *REST_R), (180, 20, -20, 0), (520, -22, -2, 0), (760, -10, -4, 0), (1450, -14, -2, 0), (1700, *REST_R)),
                  "#torso": keys((0, 0), (180, -6), (520, 16), (1450, 15), (1700, 0)), "#head": keys((0, 0), (180, -10), (560, 24), (1450, 22), (1700, 0)), "scale": keys((0, (1, 1)), (180, (0.98, 1.03)), (540, (1.03, 0.95)), (1450, (1.02, 0.96)), (1700, (1, 1)))}},
        # Looks away, understands, and looks again.
        "double_take": {"ms": 1300, "apex": 640, "with": [], "clips": {"#head": keys((0, 0), (200, 15), (520, 13, "ease_in"), (640, -17), (780, -10), (1100, -11), (1300, 0)), "#torso": keys((0, 0), (200, 4), (520, 4, "ease_in"), (640, -8), (1100, -6), (1300, 0)),
                        "scale": keys((0, (1, 1)), (520, (1.03, 0.96)), (640, (0.95, 1.07)), (800, (1, 1)), (1300, (1, 1)))}},
        "lean_in": {"ms": 1500, "apex": 320, "with": [], "clips": {"#torso": keys((0, 0), (130, -4), (340, 13), (1250, 12), (1500, 0)), "#head": keys((0, 0), (130, 3), (340, -8), (1250, -6), (1500, 0)), "scale": keys((0, (1, 1)), (340, (1.05, 1.05)), (1250, (1.05, 1.05)), (1500, (1, 1)))}},
        "shake_head": {"ms": 1000, "apex": 160, "with": [], "clips": {"#head": keys((0, 0), (160, -17), (340, 15), (520, -14), (700, 11), (1000, 0)), "#torso": keys((0, 0), (160, 2), (340, -2), (520, 2), (1000, 0))}},
        "nod": {"ms": 800, "apex": 180, "with": [], "clips": {"#head": keys((0, 0), (90, -7), (220, 19), (380, -4), (540, 15), (800, 0))}},
        "point_self": {"ms": 1100, "apex": 260, "with": ONE, "clips": {**arm("right", (0, *REST_R), (110, 24, -30, 0), (270, *CHEST), (400, CHEST[0] + 8, CHEST[1] + 6, 14), (520, *CHEST), (900, *CHEST), (1100, *REST_R)), "#head": keys((0, 0), (270, -8), (900, -6), (1100, 0))}},
        "fist_pump": {"ms": 1100, "apex": 260, "with": FIST, "clips": {**arm("right", (0, *REST_R), (110, 10, -60, 0), (270, 158, 8, 0), (470, 100, 78, 0), (640, 158, 8, 0), (800, 100, 78, 0), (1100, *REST_R)),
                      "scale": keys((0, (1, 1)), (110, (1.05, 0.94)), (270, (0.96, 1.06)), (470, (1.03, 0.97)), (640, (0.97, 1.05)), (1100, (1, 1)))}}},
    "octopus": {
        "tentacles_up": {"ms": 1300, "apex": 300, "with": [("wave", {"tentacle": n}) for n in (1, 2, 7, 8)], "clips": {"scale": keys((0, (1, 1)), (140, (1.12, 0.84)), (300, (0.9, 1.16)), (460, (1.04, 0.97)), (640, (0.98, 1.03)), (1300, (1, 1))), "#body": keys((0, 0), (140, 4), (300, -8), (640, 5), (960, -4), (1300, 0))}},
        # Grows with importance, or with anger.
        "puff_up": {"ms": 1500, "apex": 340, "with": [], "clips": {"scale": keys((0, (1, 1)), (150, (0.92, 0.92)), (340, (1.2, 1.17)), (470, (1.14, 1.13)), (1250, (1.16, 1.14)), (1500, (1, 1))), "#body": keys((0, 0), (340, -6), (1250, -5), (1500, 0))}},
        "shrink": {"ms": 1500, "apex": 300, "with": [], "clips": {"scale": keys((0, (1, 1)), (120, (1.05, 1.05)), (320, (0.86, 0.8)), (1200, (0.88, 0.83)), (1500, (1, 1))), "#body": keys((0, 0), (320, 8), (700, 5), (1200, 8), (1500, 0))}},
        "double_take": {"ms": 1300, "apex": 640, "with": [], "clips": {"#body": keys((0, 0), (220, 13), (520, 12, "ease_in"), (640, -13), (800, -7), (1300, 0)), "scale": keys((0, (1, 1)), (520, (1.05, 0.94)), (640, (0.9, 1.14)), (800, (1.02, 0.99)), (1300, (1, 1)))}},
        "lean_in": {"ms": 1500, "apex": 320, "with": [], "clips": {"#body": keys((0, 0), (130, -5), (340, 13), (1250, 11), (1500, 0)), "scale": keys((0, (1, 1)), (340, (1.1, 1.1)), (1250, (1.1, 1.1)), (1500, (1, 1)))}},
        "shake_head": {"ms": 1000, "apex": 160, "with": [], "clips": {"#body": keys((0, 0), (160, -12), (340, 12), (520, -11), (700, 9), (1000, 0))}},
        "nod": {"ms": 800, "apex": 200, "with": [], "clips": {"scale": keys((0, (1, 1)), (90, (0.98, 1.03)), (220, (1.06, 0.91)), (380, (0.99, 1.02)), (540, (1.05, 0.93)), (800, (1, 1))), "#body": keys((0, 0), (220, 5), (380, 0), (540, 4), (800, 0))}}}}


def panic(ms):
    """He grabs his head and shakes until the shot is over, which is how long this move lasts."""
    end = max(1300, ms)
    shaking = range(340, end - 200, 110)
    return {"ms": end, "apex": 200, "fade": 100, "with": BOTH, "clips": {
        **arm("left", (0, *REST_L), (200, *GRIP_L), (end - 100, *GRIP_L), (end, *REST_L)), **arm("right", (0, *REST_R), (200, *GRIP_R), (end - 100, *GRIP_R), (end, *REST_R)),
        "#torso": keys((0, 0), (90, 6), (230, -8), *((at, -8 + 3 * (-1) ** i) for i, at in enumerate(shaking)), (end, 0)),
        "#head": keys((0, 0), (90, 6), (230, -12), *((at + 40, -10 + 5 * (-1) ** i) for i, at in enumerate(shaking)), (end, 0)),
        "scale": keys((0, (1, 1)), (100, (1.05, 0.94)), (240, (0.95, 1.06)), (end - 150, (0.97, 1.04)), (end, (1, 1)))}}


NAMES = {who: list(moves) for who, moves in MOVES.items()}

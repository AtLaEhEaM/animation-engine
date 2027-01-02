"""What the characters do while they talk and listen. Code and not the model, so that every move sits on its word.

The model may ask for one move per line. The words suggest the others: "you" points, "never" shakes the head. No move
comes again while others were used less, and there is a pause between two, because a body that never rests says nothing.
"""
import re

from ..pipeline.moves import MOVES

GAP = 1150  # Between the starts of two moves, in ms.
STRONG = ("angry", "panicked", "surprised", "shocked", "excited", "annoyed")
SWEAR = r"fuck\w*|shit\w*|damn\w*|hell|crap|bloody|goddamn\w*|ass|bastard\w*|bullshit"
HUGE = r"all|every\w*|whole|huge|giant|million\w*|billion\w*|thousand\w*|hundred\w*|forever|explode\w*|explosion|boom|crash\w*|dead|die\w*|burn\w*|fire|full|\d[\d,]{2,}"
WORDS = {
    "balthazar": ((SWEAR, ("throw_hands", "facepalm", "hands_on_head")), (HUGE, ("throw_hands", "hands_on_head")), (r"no|not|never|nothing|nobody|\w+n't", ("shake_head", "shrug")), (r"i|me|my|mine|myself|i'm|i've", ("point_self",)), (r"you|your|you're|yours", ("point_other",)),
                  (r"yes|yeah|right|sure|okay|ok|fine|exactly|sold|deal", ("nod", "fist_pump")), (r"what|why|how|who|which|where", ("lean_in", "shrug", "double_take")), (r"hour\w*|minute\w*|second\w*|time|late|still|again|wait", ("check_watch",)), (r"this|that|here|there|look|see", ("point_screen",)), (r"tired|sleep|bed|monday|work|job", ("slump",))),
    "octopus": ((SWEAR, ("puff_up", "tentacles_up")), (HUGE, ("tentacles_up", "puff_up")), (r"no|not|never|nothing|nobody|\w+n't", ("shake_head",)), (r"you|your|you're|yours", ("lean_in", "point_other")), (r"yes|right|exactly|correct|good|always", ("nod",)),
                (r"this|that|here|there|look|see|each", ("point_screen",)), (r"one|only|tiny|small|single|little|secret|just", ("shrink", "lean_in")), (r"but|instead|suddenly|now", ("double_take", "lean_in")))}
# What a listener does when the other one has said something with this feeling. The first that was used least.
ANSWERS = {
    "balthazar": {"red": ("hands_on_head", "double_take", "facepalm"), "yellow": ("double_take", "lean_in", "react:surprised"), "purple": ("think", "nod", "react:confused"), "green": ("nod", "fist_pump", "react:delighted")},
    "octopus": {"confused": ("shake_head", "lean_in"), "worried": ("nod", "lean_in"), "excited": ("react:annoyed", "double_take", "shake_head"), "smug": ("react:annoyed", "double_take", "puff_up"), "angry": ("shrink", "react:delighted"),
                "panicked": ("react:delighted", "puff_up"), "surprised": ("puff_up", "nod", "react:delighted"), "exhausted": ("shake_head", "nod"), "neutral": ("nod",)}}
OTHER = {"balthazar": "octopus", "octopus": "balthazar"}


def punchy(line):
    """Whether a line deserves that the other one is seen when it lands."""
    return line["expression"] in STRONG or line["text"].rstrip()[-1:] in "!?" or re.search(rf"\b(?:{SWEAR})\b", line["text"], re.I) is not None


class Actor:
    """Chooses moves and remembers what was used."""

    def __init__(self):
        self.used, self.alone = {}, False  # Who is alone points at nobody.

    def choose(self, who, names):
        """The one that was used least, and at the same number the first."""
        name = min(names, key=lambda each: self.used.get((who, each), 0))
        self.used[who, name] = self.used.get((who, name), 0) + 1
        return name

    @staticmethod
    def spelled(who, name):
        """A move as a beat of the storyboard."""
        name, _, kind = name.partition(":")
        if name.startswith("point_") and name != "point_self":
            return {"action": "point", "params": {"at": "main_monitor" if name == "point_screen" else OTHER[who]}}
        return {"action": name, **({"params": {"kind": kind}} if kind else {})}

    def moves(self, line, words, screen, taken=0):
        """(ms from the start of the line, beat) for the moves that the words suggest. The first `taken` ms belong to another move.
        `screen` tells whether pointing at the monitor makes sense."""
        who, length = line["speaker"], words[-1]["end_ms"]
        out, free = [], taken
        for word in words:
            if len(out) >= min(3, 1 + length // 1500):
                break
            spoken = re.sub(r"[^\w',]", "", word["text"].lower()).strip("',")
            names = next((names for pattern, names in WORDS[who] if re.fullmatch(pattern, spoken)), ())
            names = [name for name in names if (screen or name != "point_screen") and not (self.alone and name == "point_other")]
            if not names:
                continue
            likely = min(names, key=lambda each: self.used.get((who, each), 0))
            begin = max(0, word["start_ms"] - MOVES[who].get(likely, {}).get("apex", 250))
            if begin < free or begin > length - 350:
                continue
            out.append((begin, self.spelled(who, self.choose(who, names))))
            free = begin + max(GAP, MOVES[who].get(likely, {}).get("ms", 1500) - 200)
        return out

    def answer(self, line):
        """What the listener does about a line."""
        who = OTHER[line["speaker"]]
        names = ANSWERS[who].get(line.get("mood") if who == "balthazar" else line["expression"], ("nod",))
        return self.spelled(who, self.choose(who, names))

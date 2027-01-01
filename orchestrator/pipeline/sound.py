"""The music and the sound effects of a video, chosen after everything else has its place.

An effect belongs to something that is seen: it plays when a thing lands and not when it begins to fall, it sounds like
what the thing is made of, and what happens while the camera shows something else stays silent. A strong moment has
room around it. The music stops for the last words of the absurd consequence and before the way out, and begins again
from its first beat with the next picture.
"""
from .pace import BEAT, GRID, MUSIC

GAINS = {"sfx.riser": -4, "sfx.scratch": -5, "sfx.typing": -4, "sfx.rattle": -4, "sfx.wrong": -4, "sfx.footstep_soft": 0, "sfx.ticks": -5, "sfx.hit": -4, "sfx.boom": -2, **{f"sfx.count_{level}": -8 for level in range(1, 5)}, **{f"sfx.note_{step}": -4 for step in range(1, 9)}}
USUAL = -3  # dB
MUSIC_DB = {"music.groove_120": -2, "music.bop_125": -11.5, "music.club_150": -12}
KINDS = {  # What things are made of.
    "clang": {"anchor", "bucket", "hammer", "trash_can", "barrel", "shopping_cart", "truck", "car", "computer", "laptop", "server", "robot", "key", "padlock", "safe", "shield", "sword", "wrench", "gear", "machine", "pipe", "tap", "ladder", "rocket", "trophy", "crown", "scales", "camera"},
    "splash": {"fish", "shark", "whale", "jellyfish", "boat", "ship", "coffee"}, "flap": {"email", "password", "paper", "paper_stack", "book", "net", "sign"}, "cash": {"coin", "money_bag", "chest"}}
ACTIONS = {  # What the parts of a diagram do.
    **dict.fromkeys(("allocate", "add_variable", "push_frame", "insert", "fill", "reveal", "reveal_node", "reveal_row", "reveal_step", "reveal_all", "connect_pointer", "visit"), "pop"),
    **dict.fromkeys(("complete_step",), "right"), **dict.fromkeys(("highlight_path", "walk_path", "swap", "move_object", "draw"), "swish_1"), "mark_leaked": "wrong",
    **dict.fromkeys(("free", "remove", "pop_frame", "disconnect_pointer"), "poof"), **dict.fromkeys(("type_command", "type_lines", "reveal_lines", "replace_lines"), "typing"), **dict.fromkeys(("compare", "set_value", "set_cell", "print_output", "highlight", "highlight_cell", "highlight_range", "highlight_lines", "highlight_point", "highlight_term", "dereference"), "tap")}
SMALL, STRONG, HUGE = 1, 2, 3
ROOM = {(SMALL, SMALL): 220, (SMALL, STRONG): 260, (STRONG, STRONG): 500, (SMALL, HUGE): 420, (STRONG, HUGE): 700, (HUGE, HUGE): 1400}  # Between two effects, in ms.
AGAIN, AGAIN_ACTING = 2200, 5000  # Before the same effect plays again, and before a move of a character is heard again. Pops may follow each other, because they climb a scale.
ACTING = {"facepalm": ("slap", 380), "double_take": ("boing", 640), "slump": ("deflate", 100), "puff_up": ("inflate", 0), "shrink": ("deflate", 0), "jump": ("boing", 0)}  # What a move sounds like, and when.
RUN = 3000  # After so long the pops begin at the bottom again.


class Cue:
    """One effect, or several that belong together: (time, asset) each."""

    def __init__(self, weight, *plays, name=None, order=0):
        self.weight, self.plays, self.order = weight, list(plays), order
        self.name = name or plays[0][1]
        self.begin, self.end = min(ms for ms, _ in plays), max(ms for ms, _ in plays)

    def crowds(self, other):
        apart = max(self.begin - other.end, other.begin - self.end)
        again = {"pop": 0, "acting": AGAIN_ACTING}.get(self.name, AGAIN) if self.name == other.name else 0
        return apart < max(again, ROOM[tuple(sorted((self.weight, other.weight)))])


def material(drawing):
    return next((kind for kind, names in KINDS.items() if drawing in names), None)


def of_scene(ms, action, drawing, big, after):
    """What is heard when something happens to a thing in a scene. `after` says when it lands, as the scene moved it."""
    kind = material(drawing)
    if action == "appear":
        return Cue(SMALL, (ms, "pop"))
    if action == "fall_in":
        return Cue(STRONG, (after[0], kind if kind and kind != "flap" else "slam" if big else "bonk"))
    if action == "pile_up":  # One knock for each that lands, as far as the ear can tell them apart, and then the number.
        heard = [after[0]]
        for landed in after:
            if landed - heard[-1] >= 95:
                heard.append(landed)
        return Cue(STRONG, *((at, f"pop_{min(5, 1 + i * 5 // len(heard))}") for i, at in enumerate(heard[:-1])), (heard[-1], kind or "slam"), name="pile")
    if action == "fly_to":
        return Cue(SMALL, (ms, "swish_1"), (after[0], kind or "plop"), name="fly")
    if action == "write":
        return Cue(STRONG, (ms + 60, "bam"))
    if action in ("cross_out", "tick"):  # The mark hits the thing after 170 ms.
        return Cue(STRONG, (ms + 170, "wrong" if action == "cross_out" else "right"))
    simple = {"grow": (SMALL, "inflate"), "shrink": (SMALL, "deflate"), "shake": (SMALL, "rattle"), "burst": (HUGE, "blast"), "vanish": (SMALL, "poof")}
    return Cue(simple[action][0], (ms, simple[action][1])) if action in simple else None


def of_part(ms, action):
    """The same for a part of a diagram."""
    return Cue(SMALL, (ms, ACTIONS[action])) if action in ACTIONS else None


def of_move(begin, action):
    """A move of a character that can be heard."""
    return Cue(SMALL, (begin + ACTING[action][1], ACTING[action][0]), name="acting") if action in ACTING else None


def of_words(ms, last):
    """Big words that fill the picture. The last ones are the punch line."""
    return Cue(STRONG, (ms, "bam")) if last else Cue(SMALL, (ms, "pop"))


def of_chart(begin, length, first, steps, best):
    """Tones that rise with the bars, and a hit when the winner lands. `steps` and `best` are shares of the length."""
    shown = steps[::max(1, -(-len(steps) // 8))]  # At most eight tones, spread over the scale.
    plays = [(begin + first * length, "ticks")] + [(begin + share * length, f"note_{i}") for i, share in enumerate(shown, 1)]
    return Cue(STRONG, *plays, *([(begin + best * length, "bam")] if best is not None else []), name="chart")


def of_actor(ms, how):
    return {"fall": Cue(STRONG, (ms + 320, "bonk")), "jump": Cue(SMALL, (ms, "boing")), "shiver": Cue(SMALL, (ms, "rattle"))}.get(how)


class SoundDesign:
    def __init__(self, compiler):
        self.c = compiler
        self.cues = []

    def add(self, cue):
        if cue:
            cue.order = len(self.cues)
            self.cues.append(cue)

    def next_cut(self, ms):
        """The cut that belongs to what begins at this time."""
        return next((cut["start_ms"] for cut in self.c.cuts if abs(cut["start_ms"] - ms) <= GRID), round(ms / GRID) * GRID)

    def design(self):
        """The lists `sfx` and `music` of the timeline."""
        music = self.music() if self.c.board.get("music", "upbeat") != "none" else []
        self.camera()
        for stage, cue in self.c.happened:
            if cue and (plays := [play for play in cue.plays if self.c.seen(stage, play[0])]):
                self.add(Cue(cue.weight, *plays, name=cue.name))
        for who, cue in self.c.acted:
            shot = next((cut for cut in reversed(self.c.cuts) if cut["start_ms"] <= cue.begin), None) if cue else None
            if shot and shot["stage"] in (*self.c.rooms.values(), "spotlight", "shock", "panic") and shot.get("subject", who) == who:
                self.add(cue)
        return self.sfx(), music

    # ---- Music

    def music(self):
        c, stops = self.c, []
        ids = [line["id"] for line in c.lines]
        for i, line in enumerate(c.lines[1:], 1):
            before, back = c.lines[i - 1], self.next_cut(c.starts[line["id"]])
            if before.get("part") == "consequence" and not stops:  # Silence under the last words of the first one, then the shock.
                begins = [c.starts[before["id"]] + word["start_ms"] for word in c.words[before["id"]]]
                stop = max((ms for ms in begins if back - 1500 <= ms <= back - 500), default=back - BEAT, key=lambda ms: -abs(back - 1000 - ms))
                self.add(Cue(HUGE, (stop - 40, "scratch"), (back, "boom"), name="shock"))
                stops.append((stop, back))
            elif line.get("part") == "fix" and before.get("part") != "fix":
                self.add(Cue(STRONG, (back - 960, "riser")))
                stops.append((back - BEAT, back))
        last = c.starts[ids[-1]] + c.lengths[ids[-1]]
        finish = -(-last // GRID) * GRID
        if c.end - finish >= 500:
            self.add(Cue(HUGE, (finish, "sting")))
        else:
            finish = c.end
        out, begin = [], 0
        for stop, back in [*(each for each in stops if each[0] > 1500), (finish, None)]:
            if stop - begin >= BEAT:
                out.append({"id": f"music_{len(out) + 1}", "asset": MUSIC, "start_ms": round(begin), "duration_ms": round(stop - begin), "loop": True, "gain_db": MUSIC_DB[MUSIC], "fade_out_ms": 30})
            begin = back
        return out

    # ---- Effects

    def camera(self):
        """What the cut itself says: a shocked face, a jump closer, a wipe to the next picture, a world that goes grey."""
        for cut in self.c.cuts:
            if cut["stage"] in ("shock", "panic"):
                self.add(Cue(HUGE, (cut["start_ms"], "boom")))
            elif "transition_in" in cut:
                self.add(Cue(SMALL, (cut["start_ms"] - 130, "swish_2")))
        for ms in self.c.punches:
            self.add(Cue(STRONG, (ms, "bam")))
        for chunk in self.c.board["chunks"]:
            for effect in chunk.get("effects", []):
                if effect["effect"] == "grey_world":
                    self.add(Cue(STRONG, (max(0, self.c.time(effect["at"]) + 280), "powerdown")))  # It begins a little before its shot.

    def sfx(self):
        """What is kept: the strongest first, and nothing that would crowd it."""
        c = self.c
        byhand = [Cue(HUGE, (c.time(sound["at"]), sound["asset"])) for chunk in c.board["chunks"] for sound in chunk["sfx"]]
        kept = []
        for cue in sorted(self.cues, key=lambda cue: (-cue.weight, cue.begin, cue.order)):
            if cue.begin < c.end - 300 and not any(max(cue.begin - other.end, other.begin - cue.end) < 300 for other in byhand) and not any(cue.crowds(other) for other in kept):
                kept.append(cue)
        out, pops, last = [], 0, -RUN
        for cue in sorted([*kept, *byhand], key=lambda cue: cue.begin):
            for ms, name in cue.plays:
                if name == "pop":
                    pops = pops % 5 + 1 if ms - last < RUN else 1
                    name, last = f"pop_{pops}", ms
                asset = name if name.startswith("sfx.") else "sfx." + name
                if 0 <= ms < c.end - 100:
                    out.append((round(ms), asset))
        out += [(ms, f"sfx.count_{level}") for ms, level in c.counted]  # Under the voice, with the counter in the corner.
        return [{"id": f"sound_{i}", "asset": asset, "start_ms": ms, "gain_db": GAINS.get(asset, USUAL)} for i, (ms, asset) in enumerate(sorted(out), 1)]

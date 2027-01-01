"""Turns a storyboard into an animation project. Ordinary code: the same storyboard always gives the same files.

Times that belong to a spoken word stay references to that word. Cuts are absolute, because they sit on the beat.
"""
import re

from ..agents.illustrator import clean_word, key_word
from ..pictures.props import PROPS
from ..pictures.shapes import draw
from . import places
from .moves import FADE, MOVES, panic
from .pace import GRID, of, plan
from .infographic import LAYOUTS, Infographic
from .scenery import Scenery, gauges
from .showing import Showing
from .sound import SoundDesign, of_chart, of_move, of_part, of_words

HOLDING = {"highlight", "highlight_cell", "highlight_range", "highlight_point", "highlight_term", "compare", "dereference", "pulse"}  # They last as long as their clip.
TAKES = {"type_lines": 1200, "reveal_lines": 700, "replace_lines": 700, "draw": 1300, "walk_path": 1800, "highlight_path": 1600, "reveal_all": 1200, "reveal": 900, "type_command": 700, "print_output": 400, "pop": 220, "highlight_lines": 300, "set_value": 450}
ACTS = {"gesture": 1500, "shrug": 1000, "think": 1500, "point": 1500, "check_watch": 1400, "react": 1000, "jump": 800, "wave": 1300, "look_at": 1200, "explain": 0, "walk_to": 700}
PUSH = {"studio_wide": 1.06, "studio_medium": 1.06, "character_closeup": 1.1, "monitor_closeup": 1.05, "concept_stage": 1.04, "floating_object_demo": 1.04}
COLORS = {"white": "text", "yellow": "warn", "red": "danger", "green": "ok", "blue": "accent"}  # Names of colours in the scheme.
CHART = {"first": 0.08, "spread": 0.55, "rise": 0.3, "race": 0.87}  # When things happen while a chart is drawn, as in engine/src/visuals/chart.cpp.
CHART_MS = 2200
# A character shot shows the character from the waist up, so that the hands are in the picture.
WAIST = {"balthazar": -415, "octopus": -25}  # What the middle of the picture shows, from the mark.
FACE = {"balthazar": -505, "octopus": -50}
CLOSE = {"wide": 1.55, "vertical": 1.95}
PANIC = 1.08  # The same for a panic, where both hands are at his head.
PUNCH = 1.25  # How much closer the camera jumps on a strong word.
SWAY = {"studio_wide": 40, "studio_medium": 55, "character_closeup": 34, "monitor_closeup": 20}  # How far the camera goes to either side during a shot, which is what shows the depth.
CAPTION = 84  # The size of the captions.
SPECIAL = {"spotlight": ("rays", 1), "shock": ("lines", 3), "panic": ("lines", 4)}  # Stages for one character: what moves behind, and how fast.
BLAZE = ["#7A0F12", "#B5201A", "#E0481C"]  # What a panic looks like, in every colour scheme.


def winner(props):
    """The number of the point that lights up at the end of a chart, or None. As find_winner() in chart.cpp."""
    kind = props.get("winner", "biggest")
    values = [(value, i) for series in props["series"] for i, value in enumerate(series["values"])]
    best = (max if kind == "biggest" else min)(value for value, _ in values)
    found = [i for value, i in values if value == best]
    return found[0] if kind != "none" and props["kind"] != "line" and len(found) == 1 and len(values) > 1 else None


def chart_moments(props):
    """When the bars of a chart rise and when its winner has landed, as shares of the clip that draws it."""
    values = props["series"][0]["values"]
    count, best = max(len(series["values"]) for series in props["series"]), winner(props)
    if props["kind"] == "race":
        lands = [CHART["first"] + CHART["race"] * value / max(max(values), 1e-9) for value in values]
    else:
        lands = [CHART["first"] + CHART["spread"] * i / count + CHART["rise"] for i in range(count)]
    if props["kind"] == "race":
        order = sorted(range(count), key=lambda i: lands[i])
        steps = [(lands[i], n) for n, i in enumerate(order)]
    else:
        steps = [(lands[i] - CHART["rise"] * 0.7, i) for i in range(count)]
    return steps, lands[best] if best is not None else None


LETTERS = {**dict.fromkeys("ijl.,:;!|' ", 0.34), **dict.fromkeys("frtI-()", 0.46), **dict.fromkeys("mwMW", 0.96), "W": 1.05}  # How wide the letters of captions are, for a size of 1.


def width_of(text):
    """About how wide a text is in the font of the captions, for a size of 1. A little too much rather than too little."""
    return sum(LETTERS.get(letter, 0.78 if letter.isupper() else 0.67 if letter.isdigit() else 0.64) for letter in text)


class Surface:
    """Where a picture is drawn, and how much room it has."""

    def __init__(self, middle, room, captions=None):
        self.middle, self.room, self.captions = middle, room, captions


SCREEN = Surface([800, 450], (1500, 800))
STAGES = {"wide": Surface([960, 465], (1560, 740), [960, 950]), "vertical": Surface([540, 800], (940, 980), [540, 1420])}


def longest(texts):
    """Never 0, because sizes are divided by it and all texts may be empty."""
    return max([1, *(len(str(t)) for t in texts)])


def depth(props):
    """How many rows a graph gets, and how many nodes the widest row has. As arrange() in engine/src/visuals/graph.cpp."""
    ids = [node["id"] for node in props["nodes"]]
    if props.get("layout", "layered") != "layered":
        return 3, 3
    ends = [(edge["from"], edge["to"]) for edge in props.get("edges", []) if edge["from"] in ids and edge["to"] in ids]
    row, state, done, back = dict.fromkeys(ids, 0), {}, [], set()

    def visit(node):
        state[node] = "open"
        for number, (a, b) in enumerate(ends):
            if a == node and state.get(b) == "open":
                back.add(number)
            elif a == node and b not in state:
                visit(b)
        state[node] = "done"
        done.append(node)

    for node in ids:
        if node not in state:
            visit(node)
    for node in reversed(done):
        for number, (a, b) in enumerate(ends):
            if a == node and number not in back:
                row[b] = max(row[b], row[a] + 1)
    return max(row.values()) + 1, max(list(row.values()).count(each) for each in row.values())


def sized(component, props, room, scale=1.0, later=()):
    """The props with sizes that use the room well. Text is as large as fits, because videos are watched on phones.
    `later` has the texts that actions write into the picture."""
    width, height = room[0] * scale, room[1] * scale
    out = dict(props)
    fit = lambda *sizes: round(max(26, min(sizes)))
    if component == "code.window":
        rows = props.get("source", "").split("\n")
        columns = longest(rows) + 5
        size = fit(84, width * 0.94 / columns / 0.6, (height - 100) / (len(rows) * 1.5))
        out.update(font_size=size, width=round(min(width, max(width * 0.6, columns * size * 0.62 + 90))))
    elif component == "code.terminal":
        size = fit(70, width * 0.9 / 24 / 0.6)
        out.update(font_size=size, width=round(min(width, 1320)), height=round(min(height, 660)))
    elif component == "diagram.flowchart":
        out.update(width=round(width), height=round(height), font_size=fit(48, width / 26))
        out["direction"] = "right" if width > height and len(props.get("nodes", [])) <= 4 else "down"
    elif component == "diagram.graph":
        rows, across = depth(props)  # The circles must not touch.
        size, letters = min(170, width / 6, width * 0.95 / across * 0.8, height * 0.95 / rows * 0.6), max(3, longest(n.get("label", n["id"]) for n in props["nodes"]))
        font = size / (letters * 0.62)
        if font < 40:  # Too long for circles of this size, so the engine draws rounded boxes.
            font = max(font, min(size * 0.5, width * 0.95 / across * 0.85 / (letters * 0.6 + 1.1)))
        out.update(width=round(width * 0.95), height=round(height * 0.95), node_size=round(size), font_size=fit(56, font))
    elif component == "diagram.table":
        columns = [longest(column) for column in zip(props["columns"], *[row + [""] * (len(props["columns"]) - len(row)) for row in props["rows"]])]
        out.update(width=round(width), font_size=fit(60, width * 0.86 / (sum(columns) + 2 * len(columns)) / 0.58, height / (len(props["rows"]) + 1) / 2))
    elif component == "diagram.chart":
        out.update(width=round(width * 0.92), height=round(height), font_size=fit(54, width / 21))
    elif component == "diagram.steps":
        out.update(width=round(width * 0.85), font_size=fit(92, height / len(props["items"]) / 1.9, width * 0.85 / (longest(props["items"]) + 4) / 0.56))
    elif component == "diagram.math":
        out.update(width=round(width), font_size=fit(150, width / max(6, len(re.sub(r"\\[a-z]+|[{}_^ ]", "", props["latex"]))) / 0.62))
    elif component == "memory.stack_heap":
        out.update(width=round(width), height=round(height), font_size=fit(44, width / 24))
    elif component == "memory.blocks":
        columns = min(len(props["cells"]), 8 if width > height else 4, props.get("columns", 8))
        cell = min(190, width / columns)
        out.update(columns=columns, cell_width=round(cell), cell_height=round(min(130, cell * 0.7)), font_size=fit(56, cell * 0.8 / longest([*props["cells"], *later]) / 0.6))
    elif component == "data.array":
        cell = min(210, width / (len(props["values"]) + 0.2) - 10)
        out.update(cell_size=round(cell), font_size=fit(84, cell * 0.8 / longest([*props["values"], *later]) / 0.6))
    return out


class Compiler:
    """`scales` shrinks single pictures and `dropped` names clips to leave out; both come from the engine's answers."""

    def __init__(self, project_id, script, storyboard, alignments, manifest_actions, assets, scales=None, dropped=(), terms=(), no_screen=()):
        self.id, self.script, self.board, self.alignments = project_id, script, storyboard, alignments
        self.channels = {(who, a["name"]): a["channels"] for a in manifest_actions for who in a["applies_to"]}
        self.assets = assets
        self.scales, self.dropped, self.terms = scales or {}, set(dropped), set(terms)
        self.no_screen = set(no_screen)  # Pictures that are not on the monitor.
        self.lines = script["lines"]
        self.words = {line["id"]: alignments[line["id"]]["words"] for line in self.lines}
        self.lengths = {line["id"]: alignments[line["id"]]["duration_ms"] for line in self.lines}
        self.size = of(storyboard)
        fits, reason = plan([self.lengths[line["id"]] for line in self.lines], self.size.longest, self.size.shortest)
        if not fits:
            raise ValueError(reason)
        starts, self.end = fits
        self.starts = {line["id"]: start for line, start in zip(self.lines, starts)}
        self.surface = STAGES[storyboard.get("format", "wide")]
        self.look = storyboard.get("look", {}).get("colors", {})
        self.draws = []  # Charts: when, how long, and their props.
        self.clips, self.objects, self.stages, self.origin = [], [], [], {}
        self.elements = []  # What the scenes show, for pipeline/busyness.py: id, kind, of, stage and size.
        self.happened, self.acted, self.punches, self.counted = [], [], [], []  # For the sounds: (stage, cue), (character, cue), when the camera jumps closer, and (ms, level) of the counter.
        self.tall = storyboard.get("format") == "vertical"
        cast = storyboard.get("cast", "both")
        self.absent = [who for who in ("balthazar", "octopus") if cast not in ("both", who)]  # Whom nobody sees. A voice alone needs its character all the same, because the engine lets only characters talk.
        self.rooms = {}  # The stage of each place.
        for chunk in storyboard["chunks"]:
            place = chunk.get("place", places.PLAIN)
            if place not in self.rooms:
                self.rooms[place] = f"studio_{len(self.rooms) + 1}" if self.rooms else "studio"
                self.stages.append({"id": self.rooms[place], "environment": place})
        self.busy, self.shaken = {}, 0

    # ---- Times ----

    def time(self, ref):
        word = self.words[ref["ref"]][ref["word"]]["start_ms" if ref["edge"] == "start" else "end_ms"] if "word" in ref else self.lengths[ref["ref"]] if ref["edge"] == "end" else 0
        return self.starts[ref["ref"]] + word + ref.get("offset_ms", 0)

    def when(self, ref, later=0):
        """Start fields for an item. What would begin before the video begins with it."""
        now = self.time(ref) + later
        if now <= 0:
            return {"start_ms": 0}
        offset = ref.get("offset_ms", 0) + later
        return {"start_ref": {k: v for k, v in {**ref, "offset_ms": offset}.items() if k != "offset_ms" or v}}

    def clip(self, id, **fields):
        if id not in self.dropped:
            self.clips.append({"id": id, **fields})

    # ---- Parts ----

    def compile(self):
        self.board_spans()
        self.shots()
        self.characters()
        self.visuals()
        gauges(self)
        self.captions()
        self.effects()
        self.sfx, self.music = SoundDesign(self).design()
        return self.project(), self.timeline()

    def board_spans(self):
        firsts = [self.starts[chunk["line_ids"][0]] for chunk in self.board["chunks"]]
        self.spans = list(zip([0, *firsts[1:]], [*firsts[1:], self.end]))

    def shots(self):
        found = []
        for chunk in self.board["chunks"]:
            for shot in chunk["shots"]:
                found.append((max(0, round(self.time(shot["start_ref"]) / GRID) * GRID), {**shot, "place": chunk.get("place", places.PLAIN)}))
        found.sort(key=lambda f: f[0])
        kept = []
        for ms, shot in found:
            if kept and ms - kept[-1][0] < GRID or ms > self.end - 400:
                continue
            same = lambda other: all(shot.get(name) == other.get(name) for name in ("stage", "place", "preset", "subject"))
            if kept and ms - kept[-1][0] <= 1000 and shot["preset"] == "character_closeup" and same(kept[-1][1]):  # The same face from the same side would only jump.
                if "punch" in shot:
                    kept[-1] = (kept[-1][0], {**kept[-1][1], "punch": shot["punch"]})
                continue
            kept.append((ms if kept else 0, shot))
        self.cuts, scenes = [], {visual["id"] for chunk in self.board["chunks"] for visual in chunk["visuals"] if visual["component"] == "scene"}
        named = {visual["id"] for chunk in self.board["chunks"] for visual in chunk["visuals"] if visual["id"] in scenes and (self.tall or any(thing.get("label") for thing in visual["props"].get("things", [])))}
        self.walks()
        for (ms, shot), stop in zip(kept, [ms for ms, _ in kept[1:]] + [self.end]):
            stage = self.rooms[shot["place"]] if shot["stage"] == "studio" else shot["stage"] if shot["stage"] in SPECIAL else "s_" + shot["stage"]
            out = {"id": shot["id"], "stage": stage, "preset": shot["preset"], "start_ms": ms}
            if "subject" in shot:
                out["subject"] = shot["subject"]
            if shot.get("transition", "cut") != "cut":
                out["transition_in"] = {"type": shot["transition"], "duration_ms": min(300, stop - ms - 100)}
            self.cuts.append(out)
            shocked = shot["stage"] in ("shock", "panic")
            self.clip(f"{shot['id']}_wobble", type="action", target="camera", action="wobble", start_ms=ms, duration_ms=stop - ms, params={"amplitude": 20, "frequency": 1.6, "tilt": 1.2} if shocked else {"amplitude": 8})
            focus = shot.get("focus")
            if focus and f"{shot['id']}_focus" not in self.dropped and shot["stage"] in named:  # Going to the thing would push its name into the captions.
                self.clip(f"{shot['id']}_focus", type="action", target="camera", action="zoom", start_ms=ms, duration_ms=min(400, stop - ms), params={"zoom": 1.12})
            elif focus and f"{shot['id']}_focus" not in self.dropped:
                self.clip(f"{shot['id']}_focus", type="action", target="camera", action="focus", start_ms=ms, duration_ms=min(400, stop - ms), params={"at": focus.replace("#", "_"), "margin": 170} if shot["stage"] in scenes else {"at": focus, "margin": 300})
            elif shot["preset"] in SWAY:
                self.film(shot, ms, stop, len(self.cuts))
            else:
                self.clip(f"{shot['id']}_push", type="action", target="camera", action="zoom_to", start_ms=ms, duration_ms=stop - ms, params={"zoom": round(PUSH[shot["preset"]], 3)})
        self.clear_view()
        for place, stage in self.rooms.items():
            if place in places.PLACES and any(cut["stage"] == stage for cut in self.cuts):
                for sheet, property, keys in places.life(place, self.tall, self.end):
                    self.clip(f"{sheet}_life", type="keyframes", target=sheet, property=property, start_ms=0, keys=keys)

    def clear_view(self):
        """The screen of a place is there in the shots that show all of the place, and not behind a character."""
        gone = {}
        for cut in self.cuts:
            place = next((place for place, stage in self.rooms.items() if stage == cut["stage"]), places.PLAIN)
            if place == places.PLAIN:
                continue
            for name in ("main_monitor", *places.HOLDERS.get(place, ())):
                hide = cut["preset"] == "character_closeup"
                if hide != gone.get(name, False):
                    self.clip(f"{cut['id']}_{name}_{'off' if hide else 'on'}", type="set", target=name, property="visible", start_ms=cut["start_ms"], value=not hide)
                    gone[name] = hide

    def walks(self):
        """Where each character stands from when on: (ms, x, y). The camera has to know before anything is acted."""
        self.spots = {}
        for who, home in (("balthazar", "left_near_monitor"), ("octopus", "right_default")):
            spots = self.spots[who] = []
            for number, chunk in enumerate(self.board["chunks"]):
                for part in chunk["characters"]:
                    if part["character"] != who:
                        continue
                    if not spots:
                        spots.append((-1, *places.mark(part.get("start_mark") or part.get("end_mark") or home, self.tall)))
                    if part.get("end_mark"):
                        spots.append((self.spans[number][0] + 900, *places.mark(part["end_mark"], self.tall)))
                    for beat in part["beats"]:
                        if beat.get("action") in ("walk_to", "run_to", "float_to") and "mark" in beat.get("params", {}):
                            spots.append((max(0, self.time(beat["at"])) + ACTS.get(beat["action"], 1200) // 2, *places.mark(beat["params"]["mark"], self.tall)))
            if not spots:
                spots.append((-1, *places.mark(home, self.tall)))
            spots.sort()

    def view(self, shot, ms, close=1.0):
        """What the camera shows for a shot: the middle and the zoom."""
        wide, high = (1080, 1920) if self.tall else (1920, 1080)
        if shot["preset"] == "studio_wide":
            return [wide / 2, high / 2], 1.0
        if shot["preset"] == "studio_medium":
            return [wide / 2, 1010 if self.tall else 575], 1.12
        if shot["preset"] == "monitor_closeup":
            return ([540, 630], 1.12) if self.tall else ([960, 390], 1.9)
        who = shot["subject"].partition("#")[0]
        _, x, y = next(spot for spot in reversed(self.spots[who]) if spot[0] <= ms)
        side = 1 if who == "balthazar" else -1  # Some room in the direction in which they look.
        return [x + side * (20 if self.tall else 90) / close, y + (FACE if close > 1 else WAIST)[who]], CLOSE["vertical" if self.tall else "wide"] * close

    def inside(self, middle, zoom):
        """The middle that the engine will use, because the picture cannot leave the stage."""
        area, (wide, high) = places.bounds(self.tall), (1080, 1920) if self.tall else (1920, 1080)
        held = lambda value, low, size, view: max(low + view / 2, min(value, low + size - view / 2))
        return [round(held(middle[0], area["x"], area["width"], wide / zoom), 1), round(held(middle[1], area["y"], area["height"], high / zoom), 1)]

    def film(self, shot, ms, stop, number):
        """The camera of a shot of the characters: slowly closer and to one side, with a jump on a strong word. The scenery slides against it."""
        middle, zoom = self.view(shot, stop if shot["preset"] == "character_closeup" else ms)
        sway, push = SWAY[shot["preset"]] * (1 if number % 2 else -1), PUSH[shot["preset"]]
        if shot["preset"] == "character_closeup" and stop - ms < 1200:
            sway, push = sway / 2, 1 + (push - 1) / 2
        views = [(ms, middle, zoom, -sway)]
        punch = round(self.time(shot["punch"])) if "punch" in shot else None
        if shot["stage"] == "panic":  # Far enough away for his arms, and the explosion around him.
            zoom *= PANIC if self.tall else PANIC * 0.86
            middle = [self.view(shot, ms)[0][0], middle[1] + (30 if self.tall else -45)]
            views = [(ms, middle, zoom * 0.72, 0), (min(ms + 260, stop - 50), middle, zoom, 0), (stop, middle, zoom * 1.1, 0)]
        elif shot["stage"] == "shock":
            middle = [middle[0], middle[1] + 30]
            views = [(ms, middle, zoom * 0.8, 0), (min(ms + 380, stop - 50), middle, zoom * 1.03, 0), (stop, middle, zoom * 1.08, 0)]
        elif punch and ms + 350 <= punch <= stop - 350:
            face, near = self.view(shot, punch, PUNCH)
            self.punches.append(punch)
            views += [(punch, middle, zoom * push, 0), (punch + 140, face, near, 0), (stop, face, near * 1.05, sway / 2)]
        else:
            views.append((stop, middle, zoom * push, sway))
        views = [(at, self.inside([middle[0] + aside, middle[1]], zoom), round(zoom, 4)) for at, middle, zoom, aside in views]
        place = shot["place"] if shot["stage"] == "studio" and shot["place"] in places.PLACES else None
        for i, ((at, here, zoom), (until, there, closer)) in enumerate(zip(views, views[1:]), 1):
            easing = "ease_out" if until - at < 400 else "linear"
            self.clip(f"{shot['id']}_zoom_{i}", type="tween", target="camera", property="zoom", start_ms=at, duration_ms=until - at, **{"from": zoom}, to=closer, easing=easing)
            self.clip(f"{shot['id']}_pan_{i}", type="tween", target="camera", property="center", start_ms=at, duration_ms=until - at, **{"from": here}, to=there, easing=easing)
            for sheet, slide in places.slides(place, self.tall, at, until, here[0], there[0]) if place else ():
                self.clip(f"{shot['id']}_{sheet}_{i}", type="tween", target=sheet, property="position.x", **slide, easing=easing)

    def free(self, who, action, begin, end, tentacles=(8,)):
        """Whether a character can do this now. The channels are taken if so."""
        channels = []
        for channel in self.channels.get((who, action), []):
            channels += ["arm_left", "arm_right"] if channel == "arm" else [f"tentacle_{n}" for n in tentacles] if channel == "tentacle" else [channel]
        taken = self.busy.setdefault(who, {})
        if any(begin < stop and end > start for channel in channels for start, stop in taken.get(channel, [])):
            return False
        for channel in channels:
            taken.setdefault(channel, []).append((begin, end))
        return True

    def characters(self):
        first = {}
        for line in self.lines:
            self.clip(f"{line['id']}_talk", type="action", target=line["speaker"], action="talk", start_ref={"ref": line["id"], "edge": "start"}, duration_ms=self.lengths[line["id"]], params={"line": line["id"]})
        for chunk in self.board["chunks"]:
            for part in chunk["characters"]:
                who = part["character"]
                start, end = part.get("start_mark"), part.get("end_mark")
                first.setdefault(who, start or end)
                if end and start and start != end:
                    begin = self.starts[chunk["line_ids"][0]] if chunk is not self.board["chunks"][0] else 0
                    if self.free(who, "run_to" if who == "balthazar" else "float_to", begin, begin + 900):
                        self.clip(f"{chunk['id']}_{who}_enter", type="action", target=who, action="run_to" if who == "balthazar" else "float_to", start_ms=begin, duration_ms=900, params={"mark": end})
                for i, beat in sorted(enumerate(part["beats"], 1), key=lambda each: each[1].get("action") != "panic"):  # A panic must not wait for his hands.
                    self.act(f"{chunk['id']}_{who}_{i}", who, beat)
        looks = {line["speaker"]: line for line in reversed(self.lines)}
        special = [name for name in SPECIAL if any(cut["stage"] == name for cut in self.cuts)]
        for name in special:
            self.stages.append({"id": name, "environment": "concept_stage"})
            self.backdrop(name, *SPECIAL[name], **({"colors": BLAZE} if name == "panic" else {"bright": True}))
            if name == "panic":
                self.explosions(name)
        for who in self.absent:
            self.clip(f"{who}_absent", type="set", target=who, property="visible", start_ms=0, value=False)
        gone = None
        for cut in self.cuts if not self.absent else ():  # A shot of one character shows that one only, not a hand of the other at the side.
            alone = cut["stage"] in special or cut["preset"] == "character_closeup"
            other = ("octopus" if cut["subject"].partition("#")[0] == "balthazar" else "balthazar") if alone else None
            if other != gone:
                for who, shown in ((gone, True), (other, False)):
                    if who:
                        self.clip(f"{cut['id']}_{who}_{'on' if shown else 'off'}", type="set", target=who, property="visible", start_ms=cut["start_ms"], value=shown)
                gone = other
        for who, mark, facing, layer in (("balthazar", "left_near_monitor", "right", "characters_front"), ("octopus", "right_default", "left", "characters_front")):
            item = {"id": who, "type": "character", "character": who, "stages": [*self.rooms.values(), *special], "layer": layer, "facing": facing, "expression": looks[who]["expression"] if who in looks else "neutral"}
            if who == "octopus":
                item["mood"] = looks[who]["mood"] if who in looks else "purple"
            self.objects.append({**item, "transform": {"mark": first.get(who) or mark}})

    def act(self, id, who, beat):
        begin = max(0, self.time(beat["at"]))
        for name, param, length in (("express", "expression", 200), ("set_mood", "mood", 250)):
            if param in beat and begin + length <= self.end and self.free(who, name, begin, begin + length):
                self.clip(f"{id}_{param}", type="action", target=who, action=name, **self.when(beat["at"]), duration_ms=length, params={param: beat[param]})
        if "action" not in beat:
            return
        action, params = beat["action"], dict(beat.get("params", {}))
        if action == "panic":
            return self.perform(id, who, panic(min(params.get("ms", 1500), self.end - 60 - begin)), action, beat["at"], begin)
        if action in MOVES[who]:
            return self.perform(id, who, MOVES[who][action], action, beat["at"], begin)
        length = ACTS.get(action, 1200)
        if action == "explain":
            line = params["line"]
            length = self.starts[line] + self.lengths[line] - begin
        length = min(length, self.end - begin - 50)
        if length >= 300 and self.free(who, action, begin, begin + length + 200):
            self.clip(f"{id}_{action}", type="action", target=who, action=action, **self.when(beat["at"]), duration_ms=length, **({"params": params} if params else {}))
            self.acted.append((who, of_move(begin, action)))
            if action == "walk_to":  # He turned the way he went.
                self.clip(f"{id}_turn", type="set", target=who, property="facing", start_ms=begin + length + 20, value="right" if who == "balthazar" else "left")

    def perform(self, id, who, move, name, at, begin):
        """A move made of joint clips. All of it or nothing, because half a move looks broken."""
        length = move["ms"]
        if begin + length > self.end - 50:
            return
        busy = {channel: list(spans) for channel, spans in self.busy.get(who, {}).items()}
        if not all([self.free(who, action, begin, begin + length, [params["tentacle"] for _, params in move["with"] if "tentacle" in params]) for action, _ in move["with"][:1]] + [self.vacant(who, part, begin, begin + length + 160) for part in move["clips"]]):
            self.busy[who] = busy
            return
        self.acted.append((who, of_move(begin, name)))
        for i, (action, params) in enumerate(move["with"], 1):
            self.clip(f"{id}_{name}_with_{i}", type="action", target=who, action=action, **self.when(at), duration_ms=length - move.get("fade", FADE), params=params)
        for part, keys in move["clips"].items():
            target, property = (who, part) if part[0] != "#" else (who + part, "rotation")
            self.clip(f"{id}_{name}_{part.strip('#')}", type="keyframes", target=target, property=property, **self.when(at), keys=keys)

    def vacant(self, who, part, begin, end):
        """As free(), for a joint or a property that a move writes."""
        taken = self.busy.setdefault(who, {}).setdefault(part, [])
        if any(begin < stop and end > start for start, stop in taken):
            return False
        taken.append((begin, end))
        return True

    # ---- Pictures ----

    def backdrop(self, stage, pattern, speed=1, **more):
        wide = self.board.get("format", "wide") == "wide"
        self.objects.append({"id": stage + "_bg", "type": "component", "component": "backdrop.pattern", "stages": [stage], "layer": "background", "z": 1, "transform": {"position": [960, 540] if wide else [540, 960]},
                             "props": {"pattern": pattern, "speed": speed, **({} if wide else {"width": 1188, "height": 2112}), **more}})

    def explosions(self, stage):
        """Behind a character who panics, one explosion after another bursts out of the middle."""
        around_him = [540, 1000] if self.tall else [960, 480]
        size = 1700
        for number, cut in enumerate(cut for cut in self.cuts if cut["stage"] == stage):
            stop = next((each["start_ms"] for each in self.cuts if each["start_ms"] > cut["start_ms"]), self.end)
            x = self.view(cut, cut["start_ms"])[0][0]
            name = f"{stage}_boom_{number}"
            self.objects.append({"id": name, "type": "group", "stages": [stage], "layer": "background", "z": 10 + number, "transform": {"position": [round(x), around_him[1]]}})
            for i, shape in enumerate(shape for part in PROPS["explosion"]["parts"] for shape in draw(part, size / 100, ink=9)):
                self.objects.append({"id": f"{name}_{i}", "parent": name, "z": i, **shape})
            self.clip(f"{name}_on", type="set", target=name, property="visible", start_ms=cut["start_ms"], value=True)
            if cut["start_ms"] > 0:
                self.clip(f"{name}_off", type="set", target=name, property="visible", start_ms=0, value=False)
            steps = max(2, int((stop - cut["start_ms"] - 40) // 240))
            rows = [{"offset_ms": i * 240, "value": [0.35, 0.35] if not i else [1.08, 1.08] if i % 2 else [0.94, 0.94], "easing": "ease_out" if not i else "ease_in_out"} for i in range(steps + 1)]
            if cut["start_ms"] + steps * 240 < self.end:
                rows[-1].pop("easing")
                self.clip(f"{name}_pulse", type="keyframes", target=name, property="scale", start_ms=cut["start_ms"], keys=rows)

    def on_screen(self, name, spans):
        """The monitor shows something for these times, but not behind a face, where it would be cut off."""
        changes, shown = {}, True
        faces = [(cut["start_ms"], stop) for cut, stop in zip(self.cuts, [c["start_ms"] for c in self.cuts[1:]] + [self.end]) if cut["stage"] in self.rooms.values() and cut["preset"] == "character_closeup"]
        for ms in sorted({0, *(ms for span in [*spans, *faces] for ms in span)}):
            changes[ms] = any(a <= ms < b for a, b in spans) and not any(a <= ms < b for a, b in faces)
        for ms, now in sorted(changes.items()):
            if ms < self.end and now != shown:
                self.clip(f"{name}_{'on' if now else 'off'}_{ms}", type="set", target=name, property="visible", start_ms=ms, value=now)
            shown = now

    def visuals(self):
        found = {}
        for number, chunk in enumerate(self.board["chunks"]):
            for visual in chunk["visuals"]:
                kept = found.setdefault(visual["id"], {"visual": visual, "background": chunk.get("background", "waves"), "beats": [], "from": self.spans[number][0], "until": 0})
                kept["until"] = self.spans[number][1]
                kept["beats"] += [(chunk["id"], i, beat) for i, beat in enumerate(visual["beats"])]
        sides = (("left_monitor", "lines", (800, 450)), ("right_monitor", "waves", (800, 450))) if places.PLAIN in self.rooms else ()
        for monitor, pattern, size in (("main_monitor", "dots", (1600, 900)), *sides):
            self.objects.append({"id": monitor + "_bg", "type": "component", "component": "backdrop.pattern", "parent": monitor + "#screen", "z": -1, "transform": {"position": [size[0] / 2, size[1] / 2]}, "props": {"pattern": pattern, "width": size[0], "height": size[1]}})
        titles = []
        for id, each in found.items():
            stage = "s_" + id
            self.stages.append({"id": stage, "environment": "concept_stage"})
            other = self.board.get("look", {}).get("neighbour") if len(self.stages) % 2 else None
            clear = "layout" in each["visual"]["props"]
            if clear and each["visual"]["props"].get("place", "stage") == "stage":
                self.backdrop(stage, each["background"], **({"colors": other} if other else {}))
            if each["visual"]["component"] == "scene":
                (Infographic if each["visual"]["props"].get("layout") in LAYOUTS else Showing if clear else Scenery)(self, id, stage, each["visual"], each["beats"], each["from"], each["until"]).build()
                titles.append((each["from"], each["until"]))
                continue
            self.backdrop(stage, each["background"], **({"colors": other} if other else {}))
            if each["visual"]["component"] == "text":
                self.big_words(id, stage, each)
                titles.append((each["from"], each["until"]))
                continue
            spots = [(id, self.surface, {"stages": [stage], "layer": "characters_back"}), (id + "_tv", SCREEN, {"parent": "main_monitor#screen"})]
            if id in self.no_screen:
                spots.pop()
                titles.append((each["from"], each["until"]))
            for name, surface, place in spots:
                component = each["visual"]["component"]
                props = sized(component, each["visual"]["props"], surface.room, self.scales.get(name, 1.0), [beat["params"]["value"] for _, _, beat in each["beats"] if "value" in beat.get("params", {})])
                self.objects.append({"id": name, "type": "component", "component": component, **place, "transform": {"position": surface.middle}, "props": props})
                self.origin[name] = id
                self.play(name, each["beats"], props if component == "diagram.chart" else None)
            if id not in self.no_screen:
                self.on_screen(id + "_tv", [(each["from"], each["until"])])
        self.screen_title(titles or [(self.end, self.end)])

    def moments(self, beats, chart=None):
        """When each beat happens: at its word, or right after the one before."""
        times, now = [], -1
        for beat in beats:
            now = max(now + 200, self.time(beat["at"]), 0)
            times.append(now)
            if chart and beat["action"] == "draw":  # Nothing else happens before most of the bars are there.
                now += CHART_MS // 2
        last = self.end - 100  # Beats that crowd at the end move back.
        for i in range(len(times) - 1, -1, -1):
            times[i] = min(times[i], last - 150)
            last = times[i]
        return times

    def play(self, name, beats, chart=None):
        """The beats of a component, one after another."""
        times = self.moments([beat for _, _, beat in beats], chart)
        for i, ((chunk, number, beat), begin) in enumerate(zip(beats, times)):
            following = times[i + 1] if i + 1 < len(times) else self.end
            length = max(120, min(CHART_MS if chart and beat["action"] == "draw" else TAKES.get(beat["action"], 550) if beat["action"] not in HOLDING else 1600, following - begin - 20))
            length = min(length, self.end - begin)
            if chart and beat["action"] == "draw" and not name.endswith("_tv"):
                self.draws.append((begin, length, chart, "s_" + name))
            elif not name.endswith("_tv"):
                self.happened.append(("s_" + name, of_part(begin, beat["action"])))
            clip = f"{name}_{chunk.removeprefix('chunk_')}_{number + 1}"
            self.origin[clip] = (chunk, number)
            self.clip(clip, type="action", target=name, action=beat["action"], **self.when(beat["at"], begin - self.time(beat["at"])), duration_ms=length, **({"params": beat["params"]} if beat.get("params") else {}))

    def big_words(self, id, stage, each):
        lines = each["visual"]["props"]["lines"]
        x, y = self.surface.middle
        size = min(230 if len(lines) > 1 else 300, self.surface.room[0] / longest(line["text"] for line in lines) / 0.64)
        size *= min(self.scales.get(f"{id}_{i}", 1.0) for i in range(1, len(lines) + 1))
        beats = {}
        for _, _, beat in each["beats"]:
            beats.setdefault(beat.get("params", {}).get("line", 1), beat)
        for i, line in enumerate(lines, 1):
            name = f"{id}_{i}"
            self.origin[name] = id
            self.objects.append({"id": name, "type": "text", "text": line["text"], "style": "title", "size": round(size), "stages": [stage], "layer": "characters_back", "color": self.color(line.get("color", "white")), "stroke": self.look.get("ink", "#17131C"), "stroke_width": round(size * 0.12),
                                 "transform": {"position": [x, round(y + (i - (len(lines) + 1) / 2) * size * 1.15)]}})
            if i not in beats:
                continue
            at = beats[i]["at"]
            begin = min(max(0, self.time(at)), self.end - 400)
            self.clip(f"{name}_hide", type="set", target=name, property="opacity", start_ms=0, value=0)
            self.clip(f"{name}_show", type="set", target=name, property="opacity", **self.when(at, begin - self.time(at)), value=1)
            self.happened.append((stage, of_words(begin, i > 1 or len(lines) == 1)))
            if i > 1 or len(lines) == 1:  # The punch line shakes the picture and draws the eye.
                self.clip(f"{name}_shake", type="action", target="camera", action="shake", **self.when(at, begin - self.time(at)), duration_ms=350, params={"amplitude": 14})
                self.burst(f"{name}_lines", stage, begin)
            pop = 1.7 if len(line["text"]) * 0.64 * size * 1.7 <= self.surface.room[0] else 0.6  # A long word grows, because it would start outside the picture.
            self.clip(f"{name}_grow", type="tween", target=name, property="scale", **self.when(at, begin - self.time(at)), duration_ms=220, **{"from": [pop, pop]}, to=[1, 1], easing="ease_out")

    def color(self, name):
        return self.look.get(COLORS[name], {"white": "#FFFFFF", "yellow": "#FFD23F", "red": "#FF5D5D", "green": "#3DDC97", "blue": "#4CC9F0"}[name])

    def seen(self, stage, ms):
        """Whether the picture shows this stage then."""
        return next((cut["stage"] for cut in reversed(self.cuts) if cut["start_ms"] <= ms), None) == stage

    def shake(self, id, stage, begin, amplitude):
        """The picture shakes, if it shows this stage then and does not shake already."""
        begin, length = round(begin), 300
        if self.seen(stage, begin) and begin + length < self.end and begin >= self.shaken:
            self.clip(id, type="action", target="camera", action="shake", start_ms=begin, duration_ms=length, params={"amplitude": amplitude})
            self.shaken = begin + length + 40

    width_of = staticmethod(width_of)

    def burst(self, id, stage, begin):
        """Lines that point at the middle, where something important has just appeared."""
        length = min(700, self.end - begin)
        if self.seen(stage, begin) and length >= 200:
            wide = self.board.get("format", "wide") == "wide"
            self.clip(id, type="effect", effect="speed_lines", start_ms=begin, duration_ms=length, params={"color": self.color("yellow"), "radius": 600 if wide else 620, "size": 46, "count": 44, "strength": 0.9})

    def screen_title(self, spans):
        """The monitor shows the title while the picture is only big words, which would be too much of the same."""
        words, rows = self.board.get("screen_title", self.script["title"]).split(), [""]
        for word in words:
            if len(rows[-1]) + len(word) > 16 and rows[-1]:
                rows.append("")
            rows[-1] = (rows[-1] + " " + word).strip()
        size = min(190, 1400 / longest(rows) / 0.6, 700 / len(rows) / 1.25)
        for i, row in enumerate(rows, 1):
            name = f"title_{i}"
            self.objects.append({"id": name, "type": "text", "text": row, "style": "title", "size": round(size), "parent": "main_monitor#screen", "color": self.color("yellow" if i == len(rows) else "white"), "transform": {"position": [800, round(450 + (i - (len(rows) + 1) / 2) * size * 1.25)]}})
            self.on_screen(name, spans)

    # ---- Captions and sound ----

    def captions(self):
        """One to three words at a time, with the word that matters in yellow capitals."""
        canvas = 1080 if self.board.get("format") == "vertical" else 1920
        room, count, now = min(canvas * 0.86, 1250) / CAPTION, 0, 1.0  # Room for the text, for a size of 1. The edge stays free.
        for line, following in zip(self.lines, [*self.lines[1:], None]):
            words, key, groups = [w["text"] for w in self.words[line["id"]]], key_word(line, self.terms), []

            def shown(group):
                """The words of a group as they are written: the one that matters in capitals, which take more room."""
                plain = [words[i].rstrip(".,;:") if i == group[-1] else words[i] for i in group]
                return " ".join(clean_word(w).upper() + ("?" if w.endswith("?") else "!" if w.endswith("!") else "") if i == key else w for i, w in zip(group, plain))

            for i, word in enumerate(words):
                full = groups and (len(groups[-1]) == 3 or width_of(shown([*groups[-1], i])) > room or words[groups[-1][-1]][-1] in ".!?,:;")
                groups.append([i]) if full or not groups else groups[-1].append(i)
            for group in groups:
                text = shown(group)
                count += 1
                at = {"ref": line["id"], "edge": "start", "word": group[0]}
                self.clip(f"caption_{count:03}", type="set", target="caption", property="text", start_ref=at, value=text)
                self.clip(f"caption_{count:03}_color", type="set", target="caption", property="color", start_ref=at, value="#FFD23F" if key in group else "#FFFFFF")
                fits = round(min(1.0, room / width_of(text)), 3)  # One word can be too long on its own.
                if fits != now:
                    self.clip(f"caption_{count:03}_size", type="set", target="caption", property="size", start_ref=at, value=round(CAPTION * fits, 1))
                    now = fits
            stop = self.starts[line["id"]] + self.lengths[line["id"]]
            if (self.starts[following["id"]] if following else self.end) - stop > 350:
                self.clip(f"caption_{count:03}_end", type="set", target="caption", property="text", start_ref={"ref": line["id"], "edge": "end"}, value=" ")
        self.objects.append({"id": "caption", "type": "text", "text": " ", "style": "title", "size": CAPTION, "stages": [s["id"] for s in self.stages], "layer": "overlay", "transform": {"position": self.surface.captions}, "color": "#FFFFFF", "stroke": "#0A0D12", "stroke_width": 20})

    def effects(self):
        for chunk in self.board["chunks"]:
            for i, effect in enumerate(chunk.get("effects", []), 1):
                begin = max(0, self.time(effect["at"]))
                self.clip(f"{chunk['id']}_effect_{i}", type="effect", effect=effect["effect"], **self.when(effect["at"]), duration_ms=min(effect["duration_ms"], self.end - begin), **{k: effect[k] for k in ("target", "params") if k in effect})
        for number, (begin, length, props, stage) in enumerate(self.draws, 1):
            steps, best = chart_moments(props)
            if length < 600 or begin + length > self.end - 300:
                continue
            self.happened.append((stage, of_chart(begin, length, CHART["first"], [share for share, _ in steps], best)))
            if best is not None:
                self.burst(f"chart_{number}_lines", stage, round(begin + best * length))

    # ---- Files ----

    def project(self):
        used = sorted({"sfx.footstep_soft"} | {each["asset"] for each in self.objects if each["type"] == "sprite"} | {s["asset"] for s in [*self.sfx, *self.music]})
        wide = self.board.get("format", "wide") == "wide"
        return {"schema_version": "1.0", "kind": "project", "id": self.id, "title": self.script["title"], "description": self.script["central_idea"], "seed": 120,
                "canvas": {"width": 1920 if wide else 1080, "height": 1080 if wide else 1920, "fps": {"num": 30, "den": 1}, "background": self.look.get("background", "#10151C")}, **({"colors": self.look} if self.look else {}),
                "stages": self.stages, "assets": [{"id": asset, "version": self.assets[asset]} for asset in used], "objects": self.objects,
                "audio_mix": {"sample_rate": 48000, "loudness_lufs": -14, "true_peak_db": -1, "duck_db": -7, "duck_attack_ms": 80, "duck_release_ms": 250, "event_sounds": {"footstep": "sfx.footstep_soft"}},
                "timeline": "timeline/timeline.json", "export": {"profile": "final", "min_duration_ms": self.size.shortest, "max_duration_ms": self.size.longest, "subtitles": True}}

    def timeline(self):
        return {"schema_version": "1.0", "kind": "timeline", "project_id": self.id, "duration_ms": self.end,
                "chunks": [{"id": chunk["id"], "start_ms": begin, "end_ms": end} for chunk, (begin, end) in zip(self.board["chunks"], self.spans)],
                "shots": self.cuts, "clips": self.clips,
                "audio": {"dialogue": [{"id": line["id"], "speaker": line["speaker"], "text": line["text"], "audio": f"audio/{line['id']}.wav", "alignment": f"audio/{line['id']}.alignment.json", "start_ms": self.starts[line["id"]], "duration_ms": self.lengths[line["id"]]} for line in self.lines],
                          "sfx": self.sfx, "music": self.music}}

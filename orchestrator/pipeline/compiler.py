"""Turns a storyboard into an animation project. Ordinary code: the same storyboard always gives the same files.

Times that belong to a spoken word stay references to that word. Cuts are absolute, because they sit on the beat.
"""
import re

from ..agents.illustrator import clean_word, key_word
from .pace import GRID, LONGEST, SHORTEST, plan
from .scenery import Scenery, gauges

HOLDING = {"highlight", "highlight_cell", "highlight_range", "highlight_point", "highlight_term", "compare", "dereference", "pulse"}  # They last as long as their clip.
TAKES = {"type_lines": 1200, "reveal_lines": 700, "replace_lines": 700, "draw": 1300, "walk_path": 1800, "highlight_path": 1600, "reveal_all": 1200, "reveal": 900, "type_command": 700, "print_output": 400, "pop": 220, "highlight_lines": 300, "set_value": 450}
ACTS = {"gesture": 1500, "shrug": 1000, "think": 1500, "point": 1500, "check_watch": 1400, "react": 1000, "jump": 800, "wave": 1300, "look_at": 1200, "explain": 0}
PUSH = {"studio_wide": 1.06, "studio_medium": 1.06, "character_closeup": 1.1, "monitor_closeup": 1.05, "concept_stage": 1.04, "floating_object_demo": 1.04}
COLORS = {"white": "text", "yellow": "warn", "red": "danger", "green": "ok", "blue": "accent"}  # Names of colours in the scheme.
CHART = {"first": 0.08, "spread": 0.55, "rise": 0.3, "race": 0.87}  # When things happen while a chart is drawn, as in engine/src/visuals/chart.cpp.
CHART_MS = 2200
CAPTION = 84  # The size of the captions.
SPECIAL = {"spotlight": ("rays", 1), "shock": ("lines", 3)}  # Stages for one character: what moves behind, and how fast.
GAINS = {"sfx.whoosh": -5, "sfx.click": -6, "sfx.pop": -3, "sfx.buzz": -4, "sfx.thud": -3, "sfx.ding": -3, "sfx.ticks": -5, "sfx.hit": -4, **{f"sfx.note_{step}": -4 for step in range(1, 9)}}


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
        fits, reason = plan([self.lengths[line["id"]] for line in self.lines])
        if not fits:
            raise ValueError(reason)
        starts, self.end = fits
        self.starts = {line["id"]: start for line, start in zip(self.lines, starts)}
        self.surface = STAGES[storyboard.get("format", "wide")]
        self.look = storyboard.get("look", {}).get("colors", {})
        self.draws = []  # Charts: when, how long, and their props.
        self.clips, self.objects, self.sfx, self.stages, self.origin = [], [], [], [{"id": "studio", "environment": "technical_studio"}], {}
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
        self.sounds()
        return self.project(), self.timeline()

    def board_spans(self):
        firsts = [self.starts[chunk["line_ids"][0]] for chunk in self.board["chunks"]]
        self.spans = list(zip([0, *firsts[1:]], [*firsts[1:], self.end]))

    def shots(self):
        found = []
        for chunk in self.board["chunks"]:
            for shot in chunk["shots"]:
                found.append((max(0, round(self.time(shot["start_ref"]) / GRID) * GRID), shot))
        found.sort(key=lambda f: f[0])
        kept = []
        for ms, shot in found:
            if kept and ms - kept[-1][0] < GRID or ms > self.end - 400:
                continue
            kept.append((ms if kept else 0, shot))
        self.cuts, scenes = [], {visual["id"] for chunk in self.board["chunks"] for visual in chunk["visuals"] if visual["component"] == "scene"}
        for (ms, shot), stop in zip(kept, [ms for ms, _ in kept[1:]] + [self.end]):
            stage = shot["stage"] if shot["stage"] == "studio" or shot["stage"] in SPECIAL else "s_" + shot["stage"]
            out = {"id": shot["id"], "stage": stage, "preset": shot["preset"], "start_ms": ms}
            if "subject" in shot:
                out["subject"] = shot["subject"]
            if shot.get("transition", "cut") != "cut":
                out["transition_in"] = {"type": shot["transition"], "duration_ms": min(300, stop - ms - 100)}
            self.cuts.append(out)
            base = {"studio_medium": 1.12, "character_closeup": 1.7 if self.board.get("format") == "vertical" else 2, "monitor_closeup": 1.12 if self.board.get("format") == "vertical" else 1.9}.get(shot["preset"], 1)
            shocked = shot["stage"] == "shock"
            self.clip(f"{shot['id']}_wobble", type="action", target="camera", action="wobble", start_ms=ms, duration_ms=stop - ms, params={"amplitude": 20, "frequency": 1.6, "tilt": 1.2} if shocked else {"amplitude": 8})
            focus = shot.get("focus")
            if focus and f"{shot['id']}_focus" not in self.dropped:
                self.clip(f"{shot['id']}_focus", type="action", target="camera", action="focus", start_ms=ms, duration_ms=min(400, stop - ms), params={"at": focus.replace("#", "_"), "margin": 170} if shot["stage"] in scenes else {"at": focus, "margin": 300})
            elif shocked:
                self.clip(f"{shot['id']}_rush", type="action", target="camera", action="dramatic_zoom", start_ms=ms, duration_ms=min(450, stop - ms), params={"zoom": 1.3})
            else:
                self.clip(f"{shot['id']}_push", type="action", target="camera", action="zoom_to", start_ms=ms, duration_ms=stop - ms, params={"zoom": round(base * PUSH[shot["preset"]], 3)})

    def free(self, who, action, begin, end):
        """Whether a character can do this now. The channels are taken if so."""
        channels = []
        for channel in self.channels.get((who, action), []):
            channels += ["arm_left", "arm_right"] if channel == "arm" else ["tentacle_8"] if channel == "tentacle" else [channel]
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
                for i, beat in enumerate(part["beats"], 1):
                    self.act(f"{chunk['id']}_{who}_{i}", who, beat)
        looks = {line["speaker"]: line for line in reversed(self.lines)}
        special = [name for name in SPECIAL if any(cut["stage"] == name for cut in self.cuts)]
        for name in special:
            self.stages.append({"id": name, "environment": "concept_stage"})
            self.backdrop(name, *SPECIAL[name], bright=True)
        for cut, stop in zip(self.cuts, [c["start_ms"] for c in self.cuts[1:]] + [self.end]):
            if cut["stage"] in special:  # Only one of them is in this picture.
                other = "octopus" if cut["subject"] == "balthazar" else "balthazar"
                self.clip(f"{cut['id']}_alone", type="set", target=other, property="visible", start_ms=cut["start_ms"], value=False)
                if stop < self.end:
                    self.clip(f"{cut['id']}_back", type="set", target=other, property="visible", start_ms=stop, value=True)
        for who, mark, facing, layer in (("balthazar", "left_near_monitor", "right", "characters_front"), ("octopus", "right_default", "left", "characters_front")):
            item = {"id": who, "type": "character", "character": who, "stages": ["studio", *special], "layer": layer, "facing": facing, "expression": looks[who]["expression"] if who in looks else "neutral"}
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
        length = ACTS.get(action, 1200)
        if action == "explain":
            line = params["line"]
            length = self.starts[line] + self.lengths[line] - begin
        length = min(length, self.end - begin - 50)
        if length >= 300 and self.free(who, action, begin, begin + length + 200):
            self.clip(f"{id}_{action}", type="action", target=who, action=action, **self.when(beat["at"]), duration_ms=length, **({"params": params} if params else {}))

    # ---- Pictures ----

    def backdrop(self, stage, pattern, speed=1, **more):
        wide = self.board.get("format", "wide") == "wide"
        self.objects.append({"id": stage + "_bg", "type": "component", "component": "backdrop.pattern", "stages": [stage], "layer": "background", "z": 1, "transform": {"position": [960, 540] if wide else [540, 960]},
                             "props": {"pattern": pattern, "speed": speed, **({} if wide else {"width": 1188, "height": 2112}), **more}})

    def on_screen(self, name, spans):
        """The monitor shows something for these times, but not behind a face, where it would be cut off."""
        changes, shown = {}, True
        faces = [(cut["start_ms"], stop) for cut, stop in zip(self.cuts, [c["start_ms"] for c in self.cuts[1:]] + [self.end]) if cut["stage"] == "studio" and cut["preset"] == "character_closeup"]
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
        for monitor, pattern, size in (("main_monitor", "dots", (1600, 900)), ("left_monitor", "lines", (800, 450)), ("right_monitor", "waves", (800, 450))):
            self.objects.append({"id": monitor + "_bg", "type": "component", "component": "backdrop.pattern", "parent": monitor + "#screen", "z": -1, "transform": {"position": [size[0] / 2, size[1] / 2]}, "props": {"pattern": pattern, "width": size[0], "height": size[1]}})
        titles = []
        for id, each in found.items():
            stage = "s_" + id
            self.stages.append({"id": stage, "environment": "concept_stage"})
            if each["visual"]["component"] == "scene":
                Scenery(self, id, stage, each["visual"], each["beats"], each["from"], each["until"]).build()
                titles.append((each["from"], each["until"]))
                continue
            other = self.board.get("look", {}).get("neighbour") if len(self.stages) % 2 else None
            self.backdrop(stage, each["background"], **({"colors": other} if other else {}))
            if each["visual"]["component"] == "text":
                self.big_words(id, stage, each)
                titles.append((each["from"], each["until"]))
                continue
            places = [(id, self.surface, {"stages": [stage], "layer": "characters_back"}), (id + "_tv", SCREEN, {"parent": "main_monitor#screen"})]
            if id in self.no_screen:
                places.pop()
                titles.append((each["from"], each["until"]))
            for name, surface, place in places:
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

    def sounds(self):
        for chunk in self.board["chunks"]:
            for i, effect in enumerate(chunk.get("effects", []), 1):
                begin = max(0, self.time(effect["at"]))
                self.clip(f"{chunk['id']}_effect_{i}", type="effect", effect=effect["effect"], **self.when(effect["at"]), duration_ms=min(effect["duration_ms"], self.end - begin), **{k: effect[k] for k in ("target", "params") if k in effect})
            for i, sound in enumerate(chunk["sfx"], 1):
                if self.time(sound["at"]) < self.end - 300:
                    self.sfx.append({"id": f"{chunk['id']}_sound_{i}", "asset": sound["asset"], **self.when(sound["at"]), "gain_db": GAINS.get(sound["asset"], -3)})
        for number, (begin, length, props, stage) in enumerate(self.draws, 1):
            def play(name, asset, share):
                self.sfx.append({"id": f"chart_{number}_{name}", "asset": asset, "start_ms": round(begin + share * length), "gain_db": GAINS[asset]})
            steps, best = chart_moments(props)
            shown = steps[::max(1, -(-len(steps) // 8))]  # At most eight tones, spread over the scale.
            if length < 600 or begin + length > self.end - 300:
                continue
            play("ticks", "sfx.ticks", CHART["first"])
            for i, (share, _) in enumerate(shown, 1):
                play(f"note_{i}", f"sfx.note_{i}", share)
            if best is not None:
                play("hit", "sfx.hit", best)
                self.burst(f"chart_{number}_lines", stage, round(begin + best * length))

    # ---- Files ----

    def project(self):
        used = sorted({"music.groove_120", "sfx.footstep_soft"} | {s["asset"] for s in self.sfx})
        wide = self.board.get("format", "wide") == "wide"
        return {"schema_version": "1.0", "kind": "project", "id": self.id, "title": self.script["title"], "description": self.script["central_idea"], "seed": 120,
                "canvas": {"width": 1920 if wide else 1080, "height": 1080 if wide else 1920, "fps": {"num": 30, "den": 1}, "background": self.look.get("background", "#10151C")}, **({"colors": self.look} if self.look else {}),
                "stages": self.stages, "assets": [{"id": asset, "version": self.assets[asset]} for asset in used], "objects": self.objects,
                "audio_mix": {"sample_rate": 48000, "loudness_lufs": -14, "true_peak_db": -1, "duck_db": -7, "duck_attack_ms": 80, "duck_release_ms": 250, "event_sounds": {"footstep": "sfx.footstep_soft"}},
                "timeline": "timeline/timeline.json", "export": {"profile": "final", "min_duration_ms": SHORTEST, "max_duration_ms": LONGEST, "subtitles": True}}

    def timeline(self):
        return {"schema_version": "1.0", "kind": "timeline", "project_id": self.id, "duration_ms": self.end,
                "chunks": [{"id": chunk["id"], "start_ms": begin, "end_ms": end} for chunk, (begin, end) in zip(self.board["chunks"], self.spans)],
                "shots": self.cuts, "clips": self.clips,
                "audio": {"dialogue": [{"id": line["id"], "speaker": line["speaker"], "text": line["text"], "audio": f"audio/{line['id']}.wav", "alignment": f"audio/{line['id']}.alignment.json", "start_ms": self.starts[line["id"]], "duration_ms": self.lengths[line["id"]]} for line in self.lines],
                          "sfx": self.sfx, "music": [{"id": "groove", "asset": "music.groove_120", "start_ms": 0, "duration_ms": self.end, "loop": True, "gain_db": -2, "fade_out_ms": 1500}]}}

"""Turns a storyboard into an animation project. Ordinary code: the same storyboard always gives the same files.

Times that belong to a spoken word stay references to that word. Cuts are absolute, because they sit on the beat.
"""
import re

from ..agents.illustrator import clean_word, key_word
from .pace import GRID, LONGEST, SHORTEST, plan

HOLDING = {"highlight", "highlight_cell", "highlight_range", "highlight_point", "highlight_term", "compare", "dereference", "pulse"}  # They last as long as their clip.
TAKES = {"type_lines": 1200, "reveal_lines": 700, "replace_lines": 700, "draw": 1300, "walk_path": 1800, "highlight_path": 1600, "reveal_all": 1200, "reveal": 900, "type_command": 700, "print_output": 400, "pop": 220, "highlight_lines": 300, "set_value": 450}
ACTS = {"gesture": 1500, "shrug": 1000, "think": 1500, "point": 1500, "check_watch": 1400, "react": 1000, "jump": 800, "wave": 1300, "look_at": 1200, "explain": 0}
PUSH = {"studio_wide": 1.06, "studio_medium": 1.06, "character_closeup": 1.1, "monitor_closeup": 1.05, "concept_stage": 1.04, "floating_object_demo": 1.04}
COLORS = {"white": "#E6EDF3", "yellow": "#EDB93A", "red": "#D0453F", "green": "#4FB286", "blue": "#5CC8FF"}
GAINS = {"sfx.whoosh": -5, "sfx.click": -6, "sfx.pop": -3, "sfx.buzz": -4, "sfx.thud": -3, "sfx.ding": -3}


class Surface:
    """Where a picture is drawn, and how much room it has."""

    def __init__(self, middle, room, captions=None):
        self.middle, self.room, self.captions = middle, room, captions


SCREEN = Surface([800, 450], (1500, 800))
STAGES = {"wide": Surface([960, 465], (1560, 740), [960, 950]), "vertical": Surface([540, 800], (940, 980), [540, 1420])}


def longest(texts):
    """Never 0, because sizes are divided by it and all texts may be empty."""
    return max([1, *(len(str(t)) for t in texts)])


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
        size = min(170, width / 6, height / 4.2)
        out.update(width=round(width * 0.95), height=round(height * 0.95), node_size=round(size), font_size=fit(56, size / (max(3, longest(n.get("label", n["id"]) for n in props["nodes"])) * 0.62)))
    elif component == "diagram.table":
        columns = [longest(column) for column in zip(props["columns"], *[row + [""] * (len(props["columns"]) - len(row)) for row in props["rows"]])]
        out.update(width=round(width), font_size=fit(60, width * 0.86 / (sum(columns) + 2 * len(columns)) / 0.58, height / (len(props["rows"]) + 1) / 2))
    elif component == "diagram.chart":
        out.update(width=round(width * 0.92), height=round(height), font_size=fit(44, width / 26))
    elif component == "diagram.steps":
        out.update(width=round(width * 0.85), font_size=fit(68, height / len(props["items"]) / 1.9, width * 0.85 / (longest(props["items"]) + 4) / 0.56))
    elif component == "diagram.math":
        out.update(width=round(width), font_size=fit(150, width / max(6, len(re.sub(r"\\[a-z]+|[{}_^ ]", "", props["latex"]))) / 0.62))
    elif component == "memory.stack_heap":
        out.update(width=round(width), height=round(height), font_size=fit(44, width / 24))
    elif component == "memory.blocks":
        columns = min(len(props["cells"]), 8 if width > height else 4, props.get("columns", 8))
        cell = min(190, width / columns)
        out.update(columns=columns, cell_width=round(cell), cell_height=round(min(130, cell * 0.7)), font_size=fit(56, cell * 0.8 / longest([*props["cells"], *later]) / 0.6))
    elif component == "data.array":
        cell = min(210, width / (len(props["values"]) + 0.5) - 14)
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
        self.clips, self.objects, self.sfx, self.stages, self.origin = [], [], [], [{"id": "studio", "environment": "technical_studio"}], {}
        self.busy = {}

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
        self.cuts = []
        for (ms, shot), stop in zip(kept, [ms for ms, _ in kept[1:]] + [self.end]):
            stage = shot["stage"] if shot["stage"] == "studio" else "s_" + shot["stage"]
            out = {"id": shot["id"], "stage": stage, "preset": shot["preset"], "start_ms": ms}
            if "subject" in shot:
                out["subject"] = shot["subject"]
            if shot.get("transition", "cut") != "cut":
                out["transition_in"] = {"type": shot["transition"], "duration_ms": min(300, stop - ms - 100)}
            self.cuts.append(out)
            base = {"studio_medium": 1.12, "character_closeup": 1.7 if self.board.get("format") == "vertical" else 2, "monitor_closeup": 1.12 if self.board.get("format") == "vertical" else 1.9}.get(shot["preset"], 1)
            focus = shot.get("focus")
            if focus and f"{shot['id']}_focus" not in self.dropped:
                self.clip(f"{shot['id']}_focus", type="action", target="camera", action="focus", start_ms=ms, duration_ms=min(400, stop - ms), params={"at": focus, "margin": 210})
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
        for who, mark, facing, layer in (("balthazar", "left_near_monitor", "right", "characters_front"), ("octopus", "right_default", "left", "characters_front")):
            item = {"id": who, "type": "character", "character": who, "stages": ["studio"], "layer": layer, "facing": facing, "expression": looks[who]["expression"] if who in looks else "neutral"}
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

    def visuals(self):
        found = {}
        for number, chunk in enumerate(self.board["chunks"]):
            for visual in chunk["visuals"]:
                kept = found.setdefault(visual["id"], {"visual": visual, "beats": [], "from": self.spans[number][0], "until": 0})
                kept["until"] = self.spans[number][1]
                kept["beats"] += [(chunk["id"], i, beat) for i, beat in enumerate(visual["beats"])]
        titles = []
        for id, each in found.items():
            stage = "s_" + id
            self.stages.append({"id": stage, "environment": "concept_stage"})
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
                self.play(name, each["beats"])
            if id in self.no_screen:
                continue
            if each["from"] > 0:
                self.clip(f"{id}_tv_off", type="set", target=id + "_tv", property="visible", start_ms=0, value=False)
                self.clip(f"{id}_tv_on", type="set", target=id + "_tv", property="visible", start_ms=each["from"], value=True)
            if each["until"] < self.end:
                self.clip(f"{id}_tv_gone", type="set", target=id + "_tv", property="visible", start_ms=each["until"], value=False)
        self.screen_title(titles or [(self.end, self.end)])

    def play(self, name, beats):
        """The beats of a component, one after another. Each gets its time at a word, or right after the one before."""
        times, now = [], -1
        for _, _, beat in beats:
            now = max(now + 200, self.time(beat["at"]), 0)
            times.append(now)
        last = self.end - 100  # Beats that crowd at the end move back.
        for i in range(len(times) - 1, -1, -1):
            times[i] = min(times[i], last - 150)
            last = times[i]
        for i, ((chunk, number, beat), begin) in enumerate(zip(beats, times)):
            following = times[i + 1] if i + 1 < len(times) else self.end
            length = max(120, min(TAKES.get(beat["action"], 550) if beat["action"] not in HOLDING else 1600, following - begin - 20))
            length = min(length, self.end - begin)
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
            self.objects.append({"id": name, "type": "text", "text": line["text"], "style": "title", "size": round(size), "stages": [stage], "layer": "characters_back", "color": COLORS[line.get("color", "white")],
                                 "transform": {"position": [x, round(y + (i - (len(lines) + 1) / 2) * size * 1.15)]}})
            if i not in beats:
                continue
            at = beats[i]["at"]
            begin = min(max(0, self.time(at)), self.end - 400)
            self.clip(f"{name}_hide", type="set", target=name, property="opacity", start_ms=0, value=0)
            self.clip(f"{name}_show", type="set", target=name, property="opacity", **self.when(at, begin - self.time(at)), value=1)
            pop = 1.7 if len(line["text"]) * 0.64 * size * 1.7 <= self.surface.room[0] else 0.6  # A long word grows, because it would start outside the picture.
            self.clip(f"{name}_grow", type="tween", target=name, property="scale", **self.when(at, begin - self.time(at)), duration_ms=220, **{"from": [pop, pop]}, to=[1, 1], easing="ease_out")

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
            self.objects.append({"id": name, "type": "text", "text": row, "style": "title", "size": round(size), "parent": "main_monitor#screen", "color": COLORS["yellow" if i == len(rows) else "white"], "transform": {"position": [800, round(450 + (i - (len(rows) + 1) / 2) * size * 1.25)]}})
            now = True
            changes = {0: False}
            for begin, until in sorted(spans):
                changes[begin] = True
                changes[until] = changes.get(until, False)
            for ms, shown in sorted(changes.items()):
                if ms < self.end and shown != now:
                    self.clip(f"{name}_{'on' if shown else 'off'}_{ms}", type="set", target=name, property="visible", start_ms=ms, value=shown)
                    now = shown

    # ---- Captions and sound ----

    def captions(self):
        """One to three words at a time, with the word that matters in yellow capitals."""
        room, count = 18 if self.board.get("format") == "vertical" else 24, 0
        for line, following in zip(self.lines, [*self.lines[1:], None]):
            words, key, groups = [w["text"] for w in self.words[line["id"]]], key_word(line, self.terms), []
            for i, word in enumerate(words):
                full = groups and (len(groups[-1]) == 3 or len(" ".join(words[j] for j in groups[-1])) + len(word) + 1 > room or words[groups[-1][-1]][-1] in ".!?,:;")
                groups.append([i]) if full or not groups else groups[-1].append(i)
            for group in groups:
                shown = [words[i].rstrip(".,;:") if i == group[-1] else words[i] for i in group]
                shown = [clean_word(w).upper() + ("?" if w.endswith("?") else "!" if w.endswith("!") else "") if i == key else w for i, w in zip(group, shown)]
                count += 1
                at = {"ref": line["id"], "edge": "start", "word": group[0]}
                self.clip(f"caption_{count:03}", type="set", target="caption", property="text", start_ref=at, value=" ".join(shown))
                self.clip(f"caption_{count:03}_color", type="set", target="caption", property="color", start_ref=at, value="#FFD23F" if key in group else "#FFFFFF")
            stop = self.starts[line["id"]] + self.lengths[line["id"]]
            if (self.starts[following["id"]] if following else self.end) - stop > 350:
                self.clip(f"caption_{count:03}_end", type="set", target="caption", property="text", start_ref={"ref": line["id"], "edge": "end"}, value=" ")
        self.objects.append({"id": "caption", "type": "text", "text": " ", "style": "title", "size": 84, "stages": [s["id"] for s in self.stages], "layer": "overlay", "transform": {"position": self.surface.captions}, "color": "#FFFFFF", "stroke": "#0A0D12", "stroke_width": 20})

    def sounds(self):
        for chunk in self.board["chunks"]:
            for i, effect in enumerate(chunk.get("effects", []), 1):
                begin = max(0, self.time(effect["at"]))
                self.clip(f"{chunk['id']}_effect_{i}", type="effect", effect=effect["effect"], **self.when(effect["at"]), duration_ms=min(effect["duration_ms"], self.end - begin), **{k: effect[k] for k in ("target", "params") if k in effect})
            for i, sound in enumerate(chunk["sfx"], 1):
                if self.time(sound["at"]) < self.end - 300:
                    self.sfx.append({"id": f"{chunk['id']}_sound_{i}", "asset": sound["asset"], **self.when(sound["at"]), "gain_db": GAINS.get(sound["asset"], -3)})

    # ---- Files ----

    def project(self):
        used = sorted({"music.groove_120", "sfx.footstep_soft"} | {s["asset"] for s in self.sfx})
        wide = self.board.get("format", "wide") == "wide"
        return {"schema_version": "1.0", "kind": "project", "id": self.id, "title": self.script["title"], "description": self.script["central_idea"], "seed": 120,
                "canvas": {"width": 1920 if wide else 1080, "height": 1080 if wide else 1920, "fps": {"num": 30, "den": 1}, "background": "#10151C"},
                "stages": self.stages, "assets": [{"id": asset, "version": self.assets[asset]} for asset in used], "objects": self.objects,
                "audio_mix": {"sample_rate": 48000, "loudness_lufs": -14, "true_peak_db": -1, "duck_db": -7, "duck_attack_ms": 80, "duck_release_ms": 250, "event_sounds": {"footstep": "sfx.footstep_soft"}},
                "timeline": "timeline/timeline.json", "export": {"profile": "final", "min_duration_ms": SHORTEST, "max_duration_ms": LONGEST, "subtitles": True}}

    def timeline(self):
        return {"schema_version": "1.0", "kind": "timeline", "project_id": self.id, "duration_ms": self.end,
                "chunks": [{"id": chunk["id"], "start_ms": begin, "end_ms": end} for chunk, (begin, end) in zip(self.board["chunks"], self.spans)],
                "shots": self.cuts, "clips": self.clips,
                "audio": {"dialogue": [{"id": line["id"], "speaker": line["speaker"], "text": line["text"], "audio": f"audio/{line['id']}.wav", "alignment": f"audio/{line['id']}.alignment.json", "start_ms": self.starts[line["id"]], "duration_ms": self.lengths[line["id"]]} for line in self.lines],
                          "sfx": self.sfx, "music": [{"id": "groove", "asset": "music.groove_120", "start_ms": 0, "duration_ms": self.end, "loop": True, "gain_db": -2, "fade_out_ms": 1500}]}}

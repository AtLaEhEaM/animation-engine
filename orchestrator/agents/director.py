"""Shots, acting, sounds and effects. This is code and not the model: the pace of the reference video follows rules.

What the rules are after (project note on the reference Short): a cut every one to two seconds, on the beat of the
music; faces for feelings, pictures for facts, and back to the same few set-ups; the listener reacts; the camera
never rests. The storyboard it writes is an ordinary file, so a person or a better model can change any of it.
"""
import copy

from ..pipeline.moves import MOVES
from ..pipeline.pace import GRID
from .acting import Actor, punchy

OTHER = {"balthazar": "octopus", "octopus": "balthazar"}
REACTIONS = {"surprised": ("surprised", "panicked", "shocked"), "annoyed": ("angry", "annoyed", "exhausted"), "confused": ("confused", "worried"), "delighted": ("excited", "happy", "satisfied", "smug")}
LISTENING = {"balthazar": {"red": "worried", "yellow": "surprised", "purple": "confused", "green": "neutral"}, "octopus": {"confused": "smug", "worried": "smug", "excited": "annoyed", "smug": "annoyed", "angry": "satisfied", "panicked": "satisfied", "surprised": "smug", "exhausted": "focused", "neutral": "focused"}}
SOUNDS = {"allocate": "sfx.pop", "add_variable": "sfx.pop", "push_frame": "sfx.pop", "insert": "sfx.pop", "fill": "sfx.pop", "reveal": "sfx.pop", "reveal_node": "sfx.pop", "reveal_row": "sfx.pop", "reveal_step": "sfx.pop", "reveal_all": "sfx.pop",
          "connect_pointer": "sfx.ding", "complete_step": "sfx.ding", "visit": "sfx.ding", "highlight_path": "sfx.whoosh", "walk_path": "sfx.whoosh", "swap": "sfx.whoosh", "move_object": "sfx.whoosh", "draw": "sfx.whoosh",
          "mark_leaked": "sfx.buzz", "free": "sfx.thud", "remove": "sfx.thud", "pop_frame": "sfx.thud", "disconnect_pointer": "sfx.thud", "pop": "sfx.thud", "print_output": "sfx.click", "type_command": "sfx.click", "type_lines": "sfx.click", "reveal_lines": "sfx.click", "compare": "sfx.click", "set_value": "sfx.click", "set_cell": "sfx.click",
          "appear": "sfx.pop", "fall_in": "sfx.thud", "pile_up": "sfx.thud", "fly_to": "sfx.whoosh", "grow": "sfx.whoosh", "shrink": "sfx.whoosh", "shake": "sfx.buzz", "burst": "sfx.hit", "vanish": "sfx.whoosh", "write": "sfx.ding", "cross_out": "sfx.buzz", "tick": "sfx.ding"}
WIDE_BEATS = {"fly_to", "pile_up", "fall_in", "burst", "grow"}  # In a scene, these need the whole picture.
CLOSE_PARTS = {"memory.stack_heap": "id", "diagram.flowchart": "node", "diagram.graph": "node"}  # The parameter that names a part worth a close look.
SHOCKED = ("shocked", "panicked", "surprised")
AWAY = 4000  # After so long without a face, in ms, the next line begins with one.
REACTIONS_MOST, PUNCHES_MOST = 7, 6  # Shots of the listener, and jumps of the camera, in one video.
SHORT, LONG = 750, 2500  # A shot should stay within these, in ms.


def snap(ms):
    return round(ms / GRID) * GRID


def reaction(expression):
    return next((kind for kind, faces in REACTIONS.items() if expression in faces), "confused")


class Director:
    def __init__(self, script, story, visuals, words, starts, end, look=None):
        """`visuals` has the picture of each chunk, `words` the word times of each line, `starts` when each line begins."""
        self.lines = {line["id"]: line for line in script["lines"]}
        self.order = [line["id"] for line in script["lines"]]
        self.script, self.story, self.visuals, self.words, self.starts, self.end = script, story, copy.deepcopy(visuals), words, starts, end
        self.look = look
        self.faces = self.shocks = 0  # Close-ups so far.
        self.seen = set()       # Pictures that have been shown.
        self.used = {"speed_lines": 0, "grey_world": 0}
        self.cuts = 0
        self.actor, self.answered, self.punched, self.last_answer = Actor(), 0, 0, None
        self.mark = "left_near_monitor"  # Where Balthazar is.
        self.away = None        # Since when only pictures were shown.

    def at(self, line, ms):
        """A place in the timeline as a reference to a line."""
        out = {"ref": line, "edge": "start"}
        return out if ms == self.starts[line] else {**out, "offset_ms": ms - self.starts[line]}

    def time(self, ref):
        return self.starts[ref["ref"]] + (self.words[ref["ref"]][ref["word"]]["start_ms"] if "word" in ref else 0) + ref.get("offset_ms", 0)

    def length(self, line):
        return self.words[line][-1]["end_ms"]

    def storyboard(self, brief):
        chunks = []
        for number, chunk in enumerate(self.story["chunks"]):
            visual = self.visuals.get(chunk["id"])
            ids = chunk["line_ids"]
            following = self.order.index(ids[-1]) + 1
            until = self.starts[self.order[following]] if following < len(self.order) else self.end
            shots = (self.scene_shots if visual and visual["component"] == "scene" else self.shots)(number, chunk, visual, until)
            background = {"background": self.look["backgrounds"][number]} if self.look else {}
            place = {"place": self.place(number)} if self.look and self.look.get("places") else {}
            chunks.append({"id": chunk["id"], "line_ids": ids, **background, **place, "shots": shots, "characters": self.acting(ids), "visuals": [visual] if visual else [],
                           "sfx": self.sounds(visual, shots), "effects": self.effects(ids, shots, until)})
        return {"schema_version": "1.0", "kind": "storyboard", "script_revision": self.script["revision"], "format": brief.get("format", "wide"), "screen_title": self.script["title"][:40],
                **({"look": {k: v for k, v in self.look.items() if k not in ("backgrounds", "places")}} if self.look else {}), "chunks": chunks}

    def place(self, number):
        """Where the two are in this part: at first in one place, then in the other, and back where it began for the end."""
        (home, *others), count = self.look["places"], len(self.story["chunks"])
        return others[0] if others and count > 1 and count / 3 <= number < (count - 1 if count > 3 else count) else home

    # ---- Shots ----

    def shots(self, number, chunk, visual, until):
        out, ids = [], chunk["line_ids"]
        beats = [self.time(b["at"]) for b in visual["beats"]] if visual else []

        def cut(ms, line, **shot):
            ms = snap(ms)
            if out and ms - out[-1]["ms"] < GRID * 2:
                return False
            out.append({"ms": ms, "line": line, **shot})
            self.away = None if "studio" == shot["stage"] else ms if self.away is None else self.away
            return True

        def face(ms, line, who):
            return cut(ms, line, stage="studio", preset="character_closeup", subject=who)

        def drawing(ms, line, **more):
            new = visual["id"] not in self.seen
            if cut(ms, line, stage=visual["id"], preset="concept_stage", **({"transition": chunk.get("transition", "cut")} if new and number else {}), **more):
                self.seen.add(visual["id"])
                return True
            return False

        for place, line in enumerate(ids):
            speaker = self.lines[line]["speaker"]
            begin = self.starts[line] if number or place else 0
            stop = self.starts[ids[place + 1]] if place + 1 < len(ids) else until
            if visual and self.length(line) >= 1600 and (speaker == "balthazar" or self.away is not None and begin - self.away > AWAY):
                # The line belongs to the face first. What the picture does then waits until it is seen.
                for beat in visual["beats"]:
                    if self.starts[line] <= self.time(beat["at"]) < begin + SHORT + 150:
                        beat["at"] = self.at(line, begin + SHORT + 150)
                beats = [self.time(b["at"]) for b in visual["beats"]]
            own = [b for b in beats if self.starts[line] <= b < stop]
            if line == self.order[-1]:  # The video ends with both of them.
                stop = max(begin + 1000, until - 1750)
            self.cuts += 1
            now = begin
            if not number and not place:  # The hook: where we are, then the face.
                cut(0, line, stage="studio", preset="studio_wide")
                now = snap(min(1500, max(1000, stop / 2)))
                face(now, line, speaker)
            elif visual and own and own[0] < begin + 650:
                drawing(begin, line)
            elif visual and visual["id"] in self.seen and speaker == "octopus" and self.cuts % 3 == 0 and not own:
                drawing(begin, line)
            elif self.cuts % 4 == 0 and not out:
                cut(begin, line, stage="studio", preset="studio_medium")
            else:
                face(begin, line, speaker)
            if visual and own and (not out or out[-1]["stage"] != visual["id"]):
                drawing(max(own[0] - 200, now + SHORT), line)
            on_picture = bool(out) and visual is not None and out[-1]["stage"] == visual["id"]
            # Long shots are broken up: a close look at what just changed, or the face of the one who listens.
            while stop - out[-1]["ms"] > LONG:
                room = stop - out[-1]["ms"]
                since = out[-1]["ms"]
                if on_picture:
                    later = [(b, beat) for b, beat in zip(beats, visual["beats"]) if since + SHORT <= b <= stop - 500]
                    part = CLOSE_PARTS.get(visual["component"])
                    named = later[-1][1].get("params", {}).get(part) if later and part else None
                    target = later[-1][0] if later else since + room // 2
                    if room > 2 * LONG - 1000 and not later:
                        cut(since + room // 2, line, stage="studio", preset="character_closeup", subject=speaker)
                        on_picture = False
                    elif named and "focus" not in out[-1]:
                        drawing(target, line, focus=f"{visual['id']}#{named}")
                    else:
                        break
                else:
                    middle = since + min(max(room // 2, SHORT), LONG - 500)
                    if out[-1].get("preset") == "character_closeup" and out[-1].get("subject") == speaker:
                        cut(middle, line, **({"stage": "studio", "preset": "studio_medium"} if self.cuts % 2 else {"stage": "studio", "preset": "character_closeup", "subject": OTHER[speaker]}))
                    else:
                        face(middle, line, speaker)
                    if out[-1]["ms"] <= since:
                        break
            if line == self.order[-1]:
                cut(stop, line, stage="studio", preset="studio_wide")
            else:
                self.answer(out, line, stop, beats, cut)
        return self.finished(chunk, out, until)

    def scene_shots(self, number, chunk, visual, until):
        """A scene fills the picture, with its characters in it. Close looks at what just happened alternate with the
        whole scene, and one face may come in between, where nothing happens."""
        ids, id, out = chunk["line_ids"], visual["id"], []
        begin = 0 if not number else self.starts[ids[0]]
        actors = {each["who"] for each in visual["props"].get("cast", [])}
        ending = max(begin + 1000, until - 1750) if ids[-1] == self.order[-1] else until

        def cut(ms, **shot):
            ms = snap(ms)
            if out and ms - out[-1]["ms"] < GRID * 2:
                return
            line = next((each for each in reversed(ids) if self.starts[each] <= ms + GRID // 2), ids[0])
            out.append({"ms": ms, "line": line, **shot})

        def scene(ms, focus=None):
            new = id not in self.seen
            cut(ms, stage=id, preset="concept_stage", **({"transition": chunk.get("transition", "cut")} if new and number else {}), **({"focus": f"{id}#{focus}"} if focus else {}))
            self.seen.add(id)

        if number:
            scene(begin)
        else:  # The hook: where we are, then the face, then the scene.
            first, second = self.lines[ids[0]], self.starts[ids[1]] if len(ids) > 1 else until
            cut(0, stage="studio", preset="studio_wide")
            cut(min(1500, max(1000, second / 3)), stage="studio", preset="character_closeup", subject=first["speaker"])
            scene(max(min(second, 3000), out[-1]["ms"] + GRID * 2))
            self.hold(visual, out[-1]["ms"], until)
        beats = [(self.time(beat["at"]), beat["action"], beat.get("params", {})) for beat in visual["beats"]]
        faces = 0
        while ending - out[-1]["ms"] > LONG:
            since = out[-1]["ms"]
            low, high = since + SHORT + 150, min(since + LONG + 100, ending - SHORT)
            close = "focus" in out[-1]
            here = [(ms, action, params) for ms, action, params in beats if low <= ms - 150 <= high]
            if here and not close and here[0][1] not in WIDE_BEATS | {"vanish"} and (part := here[0][2].get("thing") or here[0][2].get("who")):
                scene(here[0][0] - 150, part)
            elif here and (close or out[-1]["stage"] != id):
                scene(here[0][0] - 150)
            else:
                line = next((each for each in ids if low <= self.starts[each] <= high and not any(self.starts[each] - 200 <= ms < self.starts[each] + SHORT + 200 for ms, _, _ in beats)), None)
                if line and not faces and out[-1]["stage"] == id and (self.lines[line]["speaker"] not in actors or self.lines[line]["expression"] in SHOCKED):
                    faces += 1
                    cut(self.starts[line], stage="studio", preset="character_closeup", subject=self.lines[line]["speaker"])
                elif out[-1]["stage"] != id or close:
                    scene(since + (1250 if out[-1]["stage"] != id else 1750))
                else:
                    speaker = self.lines[out[-1]["line"]]["speaker"]
                    gone = {params.get("thing") for ms, action, params in beats if action in ("burst", "vanish") and ms < since + LONG}
                    recent = [params["thing"] for ms, _, params in beats if ms < since + 1500 and params.get("thing", None) not in {None, *gone}]
                    scene(since + 2000, speaker if speaker in actors else recent[-1] if recent else None)
            if out[-1]["ms"] <= since:
                break
        if ending < until:
            cut(ending, stage="studio", preset="studio_wide")
        return self.finished(chunk, out, until)

    def hold(self, visual, begin, until):
        """What happens in the scene before anybody sees it waits until the scene is there."""
        free = begin + 250
        apart = max(100, min(500, (until - 500 - free) / max(1, sum(self.time(beat["at"]) < free for beat in visual["beats"]))))
        for beat in visual["beats"]:
            if self.time(beat["at"]) < free:
                beat["at"] = self.at(beat["at"]["ref"], round(free))
                free = min(free + apart, max(begin + 250, until - 500))

    def finished(self, chunk, out, until):
        for each, following in zip(out, [*out[1:], {"ms": until}]):
            self.punch(each, following["ms"])
        for each in out:  # Every fourth face, and every shock, gets a bright background instead of the room.
            if each["preset"] == "character_closeup":
                said = self.lines[each["line"]]
                self.faces += 1
                if said["expression"] in SHOCKED and said["speaker"] == each["subject"] and self.shocks < 3:
                    self.shocks += 1
                    each["stage"] = "shock"
                elif self.faces % 4 == 0 and "punch" not in each:
                    each["stage"] = "spotlight"
        shots = []
        for i, each in enumerate(out, 1):
            shot = {k: v for k, v in each.items() if k not in ("ms", "line", "punch")}
            if "punch" in each:
                shot["punch"] = self.at(each["line"], each["punch"])
            shots.append({"id": f"{chunk['id']}_shot_{i}", **shot, "start_ref": self.at(each["line"], each["ms"])})
        self.last_shots = out
        return shots

    def answer(self, out, line, stop, beats, cut):
        """The face of the listener when a strong line lands, unless a picture still has something to show."""
        said, number = self.lines[line], self.order.index(line)
        listener, ends = OTHER[said["speaker"]], self.starts[line] + self.length(line)
        following = self.lines[self.order[number + 1]]["speaker"]
        begin = snap(max(ends - 250, out[-1]["ms"] + SHORT))
        room = stop + (GRID * 2 if following == listener else 0) - begin
        if self.answered >= REACTIONS_MOST or self.last_answer == number - 1 or not punchy(said) or out[-1].get("subject") == listener or begin > ends + 100 or room < GRID * 2 or any(begin - 100 <= beat < stop for beat in beats):
            return
        if cut(begin, line, stage="studio", preset="character_closeup", subject=listener):
            self.answered, self.last_answer = self.answered + 1, number

    def punch(self, shot, stop):
        """The camera jumps closer on the last long word of a strong line."""
        said = self.lines[shot["line"]]
        if shot["preset"] != "character_closeup" or shot["subject"] != said["speaker"] or not punchy(said) or self.punched >= PUNCHES_MOST or said["expression"] in SHOCKED:
            return
        start = self.starts[shot["line"]]
        times = [start + word["start_ms"] for word in self.words[shot["line"]] if len(word["text"].strip(".,!?;:")) > 3]
        times = [ms for ms in times if shot["ms"] + 500 <= ms <= stop - 400]
        if times:
            shot["punch"] = times[-1]
            self.punched += 1

    # ---- Acting ----

    def acting(self, ids):
        beats = {"balthazar": [], "octopus": []}
        for line in ids:
            said = self.lines[line]
            who, listener, begin, length = said["speaker"], OTHER[said["speaker"]], self.starts[line], self.length(line)
            face = {"at": self.at(line, max(0, begin - 100)), "expression": said["expression"]}
            if "mood" in said:
                face["mood"] = said["mood"]
            beats[who].append(face)
            for action in said["actions"][:1]:
                params = {"react": {"kind": reaction(said["expression"])}, "point": {"at": "main_monitor"}, "look_at": {"at": listener}, "explain": {"line": line}}.get(action, {})
                beats[who].append({"at": self.at(line, begin + (0 if action == "explain" else 150)), "action": action, **({"params": params} if params else {})})
            busy = {"point": 1600, "think": 1600, "wave": 1500, "react": 1200, "jump": 1000}.get(said["actions"][0], MOVES[who].get(said["actions"][0], {}).get("ms", 0)) if said["actions"] else 0
            shown = {shot["stage"] for shot in self.last_shots if shot["line"] == line}
            asked = 0 if said["actions"][:1] in ([], ["explain"]) else max(busy, 1300) + 200
            added = self.actor.moves(said, self.words[line], "studio" in shown, asked)
            if who == "balthazar" and not asked and length > 1800 and (not added or added[0][0] > 1500):
                beats[who].append({"at": self.at(line, begin + 100), "action": "gesture", "params": {"energy": 0.8}})
            beats[who] += [{"at": self.at(line, begin + ms), **move} for ms, move in added]
            if who == "octopus" and length > busy + 1000 and said["actions"][:1] != ["explain"]:
                beats[who].append({"at": self.at(line, begin + busy), "action": "explain", "params": {"line": line}})
            # The other one listens, and shows it.
            mirror = LISTENING[listener].get(said.get("mood") if listener == "balthazar" else said["expression"], "neutral")
            beats[listener].append({"at": self.at(line, begin + min(600, length // 2)), "expression": mirror})
            if length > 1400:
                beats[listener].append({"at": self.at(line, begin + 200), "action": "look_at", "params": {"at": who}})
            seen = next((shot["ms"] for shot in self.last_shots if shot["line"] == line and shot.get("subject") == listener and shot["ms"] > begin + length // 2), None)
            if seen is not None or punchy(said) or self.order.index(line) % 3 == 0:
                beats[listener].append({"at": self.at(line, seen if seen is not None else begin + max(300, length - 500)), **self.actor.answer(said)})
        out = [{"character": who, "beats": each} for who, each in beats.items() if each]
        self.pace(beats["balthazar"], ids)
        opening = self.lines[self.order[0]]
        if ids[0] == opening["id"] and opening["speaker"] == "balthazar" and any(word in opening["annotation"].lower() for word in ("run", "rush", "burst", "storm", "hurr")):
            out[0].update(start_mark="left_offscreen", end_mark="left_near_monitor")
        return out

    def pace(self, beats, ids):
        """Balthazar does not stand still when all of him is in the picture: he walks away from the screen and back."""
        ends = [shot["ms"] for shot in self.last_shots[1:]]
        for shot, stop in zip(self.last_shots, ends):
            if shot["preset"] in ("studio_wide", "studio_medium") and shot["ms"] > 0 and stop - shot["ms"] >= 1000 and shot["stage"] == "studio":
                self.mark = "left_default" if self.mark == "left_near_monitor" else "left_near_monitor"
                beats.append({"at": self.at(shot["line"], shot["ms"] + 100), "action": "walk_to", "params": {"mark": self.mark}})

    # ---- Sounds and effects ----

    def sounds(self, visual, shots):
        out = [{"asset": "sfx.whoosh", "at": {**shot["start_ref"], "offset_ms": shot["start_ref"].get("offset_ms", 0) - 160}} for shot in shots if shot.get("transition", "cut") != "cut"]
        last = -1000
        for beat in visual["beats"] if visual else []:
            asset, now = SOUNDS.get(beat["action"]), self.time(beat["at"])
            if visual["component"] == "diagram.chart" and beat["action"] == "draw":  # The compiler gives it tones that rise with its bars.
                continue
            if asset and now - last >= 350:
                out.append({"asset": asset, "at": beat["at"]})
                last = now
        return out

    def effects(self, ids, shots, until):
        """Speed lines for a shock, a grey world for a disaster, a few times in a video."""
        out, times = [], [s["ms"] for s in self.last_shots] + [until]
        for shot, begin, stop in zip(shots, times, times[1:]):
            if shot.get("preset") != "character_closeup" or stop - begin < 500:
                continue
            said = self.lines[shot["start_ref"]["ref"]]
            if said["speaker"] != shot["subject"]:
                continue
            kind = "speed_lines" if said["expression"] in SHOCKED else "grey_world" if said["expression"] == "angry" or said.get("mood") == "red" else None
            if not kind or self.used[kind] >= (3 if kind == "speed_lines" else 2):
                continue
            self.used[kind] += 1
            early = min(300, begin)
            out.append({"effect": kind, "target": shot["subject"], "at": {**shot["start_ref"], "offset_ms": shot["start_ref"].get("offset_ms", 0) - early}, "duration_ms": min(stop - begin + early, 15000), **({"params": {"strength": 0.75}} if kind == "speed_lines" else {})})
        return out

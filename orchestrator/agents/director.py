"""Shots, acting and effects. This is code and not the model: the pace of the reference video follows rules.

What the rules are after (project note on the reference Short): a cut every one to two seconds, on the beat of the
music; faces for feelings, pictures for facts, and back to the same few set-ups; the listener reacts; the camera
never rests. The storyboard it writes is an ordinary file, so a person or a better model can change any of it.
"""
import copy, re

from ..kinds import DEFAULT_LENGTH
from ..pipeline.moves import MOVES
from ..pipeline.pace import GRID
from .acting import SWEAR, Actor, punchy

OTHER = {"balthazar": "octopus", "octopus": "balthazar"}
REACTIONS = {"surprised": ("surprised", "panicked", "shocked"), "annoyed": ("angry", "annoyed", "exhausted"), "confused": ("confused", "worried"), "delighted": ("excited", "happy", "satisfied", "smug")}
LISTENING = {"balthazar": {"red": "worried", "yellow": "surprised", "purple": "confused", "green": "neutral"}, "octopus": {"confused": "smug", "worried": "smug", "excited": "annoyed", "smug": "annoyed", "angry": "satisfied", "panicked": "satisfied", "surprised": "smug", "exhausted": "focused", "neutral": "focused"}}
CLOSE_PARTS = {"memory.stack_heap": "id", "diagram.flowchart": "node", "diagram.graph": "node"}  # The parameter that names a part worth a close look.
SHOCKED = ("shocked", "panicked", "surprised")
AWAY = 4000  # After so long without a face, in ms, the next line begins with one.
REACTIONS_MOST, PUNCHES_MOST = 7, 6  # Shots of the listener, and jumps of the camera, in one video.
FULL = 0.5  # This share of the video shows pictures without the characters.
PANICS, PANIC = 2, 3200  # So many outbursts fill the picture, each for so long at most, in ms.
SHORT, LONG = 750, 2500  # A shot should stay within these, in ms.


def snap(ms):
    return round(ms / GRID) * GRID


def outbursts(lines, least=1):
    """The lines that Balthazar screams alone in the picture, his hands at his head: the loudest one of every video, and one more.
    `least` is how loud the first has to be."""
    def loud(line):
        text = line["text"]
        return 3 * bool(re.search(r"\bwh(?:at|y|o|ere) the (?:hell|fuck)", text, re.I)) + 2 * (line["expression"] in SHOCKED) + ("!" in text) + bool(re.search(rf"\b(?:{SWEAR})\b", text, re.I)) + (line.get("part") == "consequence")
    found = []
    for number, line in sorted(enumerate(lines), key=lambda each: (-loud(each[1]), each[0])):
        if line["speaker"] == "balthazar" and number < len(lines) - 1 and loud(line) >= (4 if found else least) and all(abs(number - other) > 3 for other in found) and len(found) < PANICS:
            found.append(number)
    return {lines[number]["id"] for number in found}


def reaction(expression):
    return next((kind for kind, faces in REACTIONS.items() if expression in faces), "confused")


class Director:
    def __init__(self, script, story, visuals, words, starts, end, look=None, cast="both"):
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
        self.cast = cast
        self.seen_ones = {"both": ("balthazar", "octopus"), "narrator": ()}.get(cast, (cast,))  # The characters that can be seen.
        self.actor.alone = cast != "both"
        self.outbursts = (outbursts(script["lines"], 4 if "scene" in script["lines"][0] else 1)) if cast == "both" else set()
        self.full = 0           # So long only pictures were seen, in ms.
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
            shots = (self.told_shots if visual and self.cast != "both" else self.scene_shots if visual and visual["component"] == "scene" else self.shots)(number, chunk, visual, until)
            background = {"background": self.look["backgrounds"][number]} if self.look else {}
            place = {"place": self.place(number)} if self.look and self.look.get("places") else {}
            chunks.append({"id": chunk["id"], "line_ids": ids, **background, **place, "shots": shots, "characters": self.acting(ids), "visuals": [visual] if visual else [],
                           "sfx": [], "effects": self.effects(ids, shots, until)})
        chosen = {"cast": (self.cast, "both"), "target_duration_ms": (brief.get("target_duration_ms", DEFAULT_LENGTH), DEFAULT_LENGTH), "music": (brief.get("music", "upbeat"), "upbeat")}
        return {"schema_version": "1.0", "kind": "storyboard", "script_revision": self.script["revision"], "format": brief.get("format", "wide"), **{key: value for key, (value, usual) in chosen.items() if value != usual}, "screen_title": self.script["title"][:40],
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
        """While Octavius explains, the picture fills the screen. While Balthazar answers, his face does. Nothing is seen at the
        same time as something else. A long explanation gets a closer look, or the face of the one who explains."""
        ids, id, out = chunk["line_ids"], visual["id"], []
        begin = 0 if not number else self.starts[ids[0]]
        final = ids[-1] == self.order[-1]
        ending = max(begin + 1000, until - 1750) if final else until

        def cut(ms, **shot):
            ms = snap(ms)
            if out and ms - out[-1]["ms"] < GRID * 2:
                return False
            line = next((each for each in reversed(ids) if self.starts[each] <= ms + GRID // 2), ids[0])
            if out and out[-1]["stage"] == id:
                self.full += ms - out[-1]["ms"]
            out.append({"ms": ms, "line": line, **shot})
            return True

        def scene(ms, focus=None):
            new = id not in self.seen
            if not focus and out and out[-1]["stage"] == id and "focus" not in out[-1]:  # It is there already.
                return
            if cut(ms, stage=id, preset="concept_stage", **({"transition": chunk.get("transition", "cut")} if new and number else {}), **({"focus": f"{id}#{focus}"} if focus else {})):
                self.seen.add(id)

        def face(ms, who):
            return cut(ms, stage="studio", preset="character_closeup", subject=who)

        # The picture alone, unless it is one in which the characters are. Then it does not count.
        clear, listed = not visual["props"].get("cast"), visual["props"].get("layout") in ("steps", "comparison", "facts")
        behind = lambda ms: clear and self.full + (ms - out[-1]["ms"] if out and out[-1]["stage"] == id else 0) < FULL * (ms - 3000)
        beats = [self.time(beat["at"]) for beat in visual["beats"]]
        busy = lambda low, high: any(low <= ms < high for ms in beats)
        spans = []  # Who talks, from when to when. Lines of one speaker after another are one.
        for place, line in enumerate(ids):
            start, stop = self.starts[line] if number or place else 0, self.starts[ids[place + 1]] if place + 1 < len(ids) else ending
            who = self.lines[line]["speaker"]
            if spans and spans[-1][0] == who and line not in self.outbursts and ids[place - 1] not in self.outbursts:
                spans[-1][2] = stop
            else:
                spans.append([who, start, stop])
        if not any(who == "octopus" for who, _, _ in spans):  # Then the picture comes after his face.
            who, start, stop = spans[-1]
            spans[-1:] = [[who, start, (start + stop) // 2], ["octopus", (start + stop) // 2, stop]]
        if not number:  # The hook: where we are, then the face, then the picture.
            cut(0, stage="studio", preset="studio_wide")
            opening = self.starts[ids[1]] if len(ids) > 1 else until // 2
            face(min(1500, max(1000, opening / 3)), self.lines[ids[0]]["speaker"])
            seen = max(min(opening, 3400), out[-1]["ms"] + GRID * 2)
            spans = [[who, max(start, seen), stop] for who, start, stop in spans if stop > seen + GRID]
        looks = 0
        for who, start, stop in spans:
            if who == "balthazar":
                self.cuts += 1
                shouted = next((line for line in ids if line in self.outbursts and start <= self.starts[line] + GRID and self.starts[line] < stop), None)
                if shouted:
                    cut(start, stage="panic", preset="character_closeup", subject=who)
                    until_then = min(stop, start + PANIC)
                else:
                    face(start, who)
                    until_then = start + (1450 if behind(stop) or listed else LONG)
                if id in self.seen or clear and not listed:  # He goes on talking, and the picture is seen again.
                    if stop - until_then >= SHORT:
                        scene(until_then)
                        while stop - out[-1]["ms"] > LONG + 1500 and not listed:
                            since = out[-1]["ms"]
                            face(since + 2000, who) if out[-1]["stage"] == id else scene(since + 1450)
                            if out[-1]["ms"] <= since:
                                break
                elif stop - until_then >= SHORT:
                    cut(until_then, stage="studio", preset="studio_medium")
                continue
            new = id not in self.seen
            scene(start)
            if new:
                self.hold(visual, out[-1]["ms"], until)
                beats = [self.time(beat["at"]) for beat in visual["beats"]]
            while stop - out[-1]["ms"] > LONG + 700 and not listed:  # An infographic stays until it has been read.
                since = out[-1]["ms"]
                at = since + 2000
                if out[-1]["stage"] != id:
                    scene(since + 1450)
                elif not busy(at - 1100, at + 1700) and stop - at > 1200:
                    looks += 1
                    if visual["props"].get("layout") == "one" and (looks % 2 or behind(stop)) and "focus" not in out[-1]:
                        scene(at, "thing")
                    elif not behind(stop):
                        face(at, "octopus")
                    else:
                        break
                else:  # Something happens, so the picture stays until it has been seen.
                    free = next((ms for ms in range(at, stop - 1200, GRID) if not busy(ms - 1100, ms + 1500)), None)
                    if behind(stop) or free is None or not face(free, "octopus"):
                        break
                if out[-1]["ms"] <= since:
                    break
        if final and ending < until:
            cut(ending, stage="studio", preset="studio_wide")
        if out[-1]["stage"] == id:
            self.full += until - out[-1]["ms"]
        return self.finished(chunk, out, until)

    def told_shots(self, number, chunk, visual, until):
        """One voice tells it, so the picture stays, and a closer look and the whole take turns. Who tells it is seen at the beginning,
        at the end and now and then between pictures. A narrator is never seen."""
        ids, id, out, who = chunk["line_ids"], visual["id"], [], next(iter(self.seen_ones), None)
        begin, scene = self.starts[ids[0]] if number else 0, visual["component"] == "scene"
        ending = max(begin + 1000, until - 1750) if who and ids[-1] == self.order[-1] else until

        def cut(ms, **shot):
            ms = snap(ms)
            if out and ms - out[-1]["ms"] < GRID * 2:
                return False
            line = next((each for each in reversed(ids) if self.starts[each] <= ms + GRID // 2), ids[0])
            out.append({"ms": ms, "line": line, **shot})
            return True

        def picture(ms, **more):
            new = id not in self.seen
            if cut(ms, stage=id, preset="concept_stage", **({"transition": chunk.get("transition", "cut")} if new and number else {}), **more) and new:
                self.seen.add(id)
                self.hold(visual, out[-1]["ms"], until)

        face = lambda ms: cut(ms, stage="studio", preset="character_closeup", subject=who)
        now = begin
        if who and not number:  # The hook: where we are, then the face, then the picture.
            cut(0, stage="studio", preset="studio_wide")
            face(1000)
            now = min(3000, max(2000, until * 0.45))
        elif who and number % 3 == 0 and ending - begin > 3200:
            face(begin)
            now = begin + 1450
        picture(now)
        steady = not scene or visual["props"].get("layout") != "one"  # Only one large thing is worth a closer look.
        beats = [self.time(beat["at"]) for beat in visual["beats"]]
        busy = lambda ms: any(ms - 1100 <= beat < ms + 1300 for beat in beats)
        while ending - out[-1]["ms"] > LONG + 1100:
            since = out[-1]["ms"]
            at = next((ms for ms in range(snap(since + 2100), int(ending - 1200), GRID) if not busy(ms)), None)
            if at is None:
                break
            if "focus" in out[-1] or out[-1]["stage"] != id:
                picture(at)
            elif not steady:
                picture(at, focus=f"{id}#thing")
            elif who and not scene:
                face(at)
            else:
                break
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
            if each["preset"] == "character_closeup" and each["stage"] != "panic":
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
        if not self.seen_ones:
            return []
        beats, both = {"balthazar": [], "octopus": []}, len(self.seen_ones) == 2
        for line in ids:
            said = self.lines[line]
            who, listener, begin, length = said["speaker"], OTHER[said["speaker"]], self.starts[line], self.length(line)
            face = {"at": self.at(line, max(0, begin - 100)), "expression": said["expression"]}
            if "mood" in said:
                face["mood"] = said["mood"]
            beats[who].append(face)
            screams = next((shot["ms"] for shot in self.last_shots if shot["line"] == line and shot["stage"] == "panic"), None)
            if screams is not None:
                stop = min([shot["ms"] for shot in self.last_shots if shot["ms"] > screams] + [begin + length + 200])
                face["expression"] = "panicked"
                beats[who].append({"at": self.at(line, screams), "action": "panic", "params": {"ms": round(stop - screams + 100)}})
                said = {**said, "actions": []}
            for action in said["actions"][:1]:
                if action == "look_at" and not both:  # Nobody is there.
                    continue
                params = {"react": {"kind": reaction(said["expression"])}, "point": {"at": "main_monitor"}, "look_at": {"at": listener}, "explain": {"line": line}}.get(action, {})
                beats[who].append({"at": self.at(line, begin + (0 if action == "explain" else 150)), "action": action, **({"params": params} if params else {})})
            busy = {"point": 1600, "think": 1600, "wave": 1500, "react": 1200, "jump": 1000}.get(said["actions"][0], MOVES[who].get(said["actions"][0], {}).get("ms", 0)) if said["actions"] else 0
            shown = {shot["stage"] for shot in self.last_shots if shot["line"] == line}
            asked = 0 if said["actions"][:1] in ([], ["explain"]) else max(busy, 1300) + 200
            added = self.actor.moves(said, self.words[line], "studio" in shown, asked) if screams is None else []
            if who == "balthazar" and screams is None and not asked and length > 1800 and (not added or added[0][0] > 1500):
                beats[who].append({"at": self.at(line, begin + 100), "action": "gesture", "params": {"energy": 0.8}})
            beats[who] += [{"at": self.at(line, begin + ms), **move} for ms, move in added]
            if who == "octopus" and length > busy + 1000 and said["actions"][:1] != ["explain"]:
                beats[who].append({"at": self.at(line, begin + busy), "action": "explain", "params": {"line": line}})
            if not both:
                continue
            # The other one listens, and shows it.
            mirror = LISTENING[listener].get(said.get("mood") if listener == "balthazar" else said["expression"], "neutral")
            beats[listener].append({"at": self.at(line, begin + min(600, length // 2)), "expression": mirror})
            if length > 1400:
                beats[listener].append({"at": self.at(line, begin + 200), "action": "look_at", "params": {"at": who}})
            seen = next((shot["ms"] for shot in self.last_shots if shot["line"] == line and shot.get("subject") == listener and shot["ms"] > begin + length // 2), None)
            if seen is not None or punchy(said) or self.order.index(line) % 3 == 0:
                at = seen if seen is not None else begin + max(300, length - 500)
                if self.in_view(listener, at) and not self.about_to_act(listener, line, at):
                    beats[listener].append({"at": self.at(line, at), **self.actor.answer(said)})
        out = [{"character": who, "beats": each} for who, each in beats.items() if each]
        if beats["balthazar"]:
            self.pace(beats["balthazar"], ids)
        opening = self.lines[self.order[0]]
        if ids[0] == opening["id"] and opening["speaker"] == "balthazar" and any(word in opening["annotation"].lower() for word in ("run", "rush", "burst", "storm", "hurr")):
            out[0].update(start_mark="left_offscreen", end_mark="left_near_monitor")
        return out

    def in_view(self, who, ms):
        """Whether a character can be seen then. A move that nobody sees would only keep his arms busy, and its end would be seen."""
        shot = next((shot for shot in reversed(self.last_shots) if shot["ms"] <= ms), self.last_shots[0])
        return shot["stage"] == "studio" and shot["preset"] != "character_closeup" or str(shot.get("subject")).partition("#")[0] == who

    def about_to_act(self, who, line, ms):
        """Whether he speaks next with a move of his own, which the answer to this line would take the arms from."""
        following = self.order[self.order.index(line) + 1:][:1]
        said = self.lines[following[0]] if following else None
        return said is not None and said["speaker"] == who and bool(said["actions"]) and self.starts[following[0]] + 150 - ms < 1500

    def pace(self, beats, ids):
        """Balthazar does not stand still when all of him is in the picture: he walks away from the screen and back."""
        ends = [shot["ms"] for shot in self.last_shots[1:]]
        for shot, stop in zip(self.last_shots, ends):
            if shot["preset"] in ("studio_wide", "studio_medium") and shot["ms"] > 0 and stop - shot["ms"] >= 1000 and shot["stage"] == "studio":
                self.mark = "left_default" if self.mark == "left_near_monitor" else "left_near_monitor"
                beats.append({"at": self.at(shot["line"], shot["ms"] + 100), "action": "walk_to", "params": {"mark": self.mark}})

    # ---- Effects ----

    def effects(self, ids, shots, until):
        """Speed lines for a shock, a grey world for a disaster, a few times in a video."""
        out, times = [], [s["ms"] for s in self.last_shots] + [until]
        for shot, begin, stop in zip(shots, times, times[1:]):
            if shot.get("preset") != "character_closeup" or stop - begin < 500:
                continue
            said = self.lines[shot["start_ref"]["ref"]]
            if said["speaker"] != shot["subject"]:
                continue
            kind = "speed_lines" if said["expression"] in SHOCKED or shot["stage"] == "panic" else "grey_world" if said["expression"] == "angry" or said.get("mood") == "red" else None
            if not kind or self.used[kind] >= (3 if kind == "speed_lines" else 2):
                continue
            self.used[kind] += 1
            early = min(300, begin)
            out.append({"effect": kind, "target": shot["subject"], "at": {**shot["start_ref"], "offset_ms": shot["start_ref"].get("offset_ms", 0) - early}, "duration_ms": min(stop - begin + early, 15000), **({"params": {"strength": 0.75}} if kind == "speed_lines" else {})})
        return out

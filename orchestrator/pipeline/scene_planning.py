"""Turns what a chunk shows, in the model's words, into a picture with one clear thing: finds the drawing, the layout and the moments."""
import re, time

from ..agents import artist
from ..agents.doubts import numbers
from ..agents.illustrator import HAPPENS, find_word
from ..drawings import Drawings
from ..pictures import props as kit
from ..providers import ProviderError
from . import infographic
from .showing import ROWS, home

NOT_SEEN = {"question_mark", "arrow", "star", "heart", "hand", "key", "eye", "table", "wave", "leaf", "film", "flag", "map", "sign", "tap", "trap", "wall", "button", "road", "door", "fire", "person", "machine", "bank", "chip", "plant", "net", "pipe", "monster", "bug", "window", "crown", "cloud", "scales", "shield", "shelf", "bridge", "mirror", "trap", "horse", "wheel", "box", "book", "server", "king",
            "well", "ring", "goal", "stage", "bow", "fork", "mouse", "drum", "bear", "judge", "runner", "rose", "scroll", "mask", "fence", "bell", "woman", "family", "plate", "desert", "drone", "statue", "puzzle", "angel", "devil", "compass", "torch", "ticket"}  # Or they mean something else, such as the banks of an engine.  # In a spoken line these words hardly ever mean the thing.
EXPLODES = re.compile(r"\b(?:explo\w*|blow\w*|blew|burst\w*|bang\w*|boom\w*|crash\w*|bomb\w*|detonat\w*)\b", re.I)
TIMES = {"night": r"(?:mid)?night|moonlight|moonlit", "storm": r"(?<!dust )(?<!sand )storm|thunder\w*|hurricane", "sunset": r"sunset|dusk|dawn|sunrise", "day": r"morning|noon|daylight|next day|sunny"}
WITH_HIM = 2  # So many pictures may have Balthazar in them.


def octavius(lines):
    """The lines during which the picture is seen."""
    return [line for line in lines if line["speaker"] == "octopus"] or lines


def spoken_of(lines):
    """The drawing of a thing that is named in what Octavius says. Only for things of two words or long ones, which mean only one thing."""
    for line in octavius(lines):
        words = line["text"].split()
        for i in range(len(words)):
            for length in (3, 2, 1):
                said = " ".join(words[i:i + length])
                name = kit.find(said)
                if name and name not in NOT_SEEN and kit.plain(name.replace("_", " ")) == kit.plain(said):
                    return name
    return None


def times(lines):
    """The time of day in each line of a story: the last one that was spoken of. The roast jokes about nights, so there it is always day."""
    out, now = {}, "day"
    for line in lines:
        said = [(found.start(), time) for time, words in TIMES.items() for found in re.finditer(rf"\b(?:{words})\b", line["text"], re.I)] if "scene" in line else []
        now = max(said)[1] if said else now
        out[line["id"]] = now
    return out


def counts(lines):
    """The number that the counter shows while a line is said."""
    out, now = {}, None
    for line in lines:
        now = line.get("gauge") or (None if line.get("part") in ("fix", "lesson") else now)
        if now:
            out[line["id"]] = now
    return out


class Planner:
    """Finds the pictures of one video, one after another."""

    def __init__(self, sheet, script, drawer=None, library={}):
        self.topic, self.counters = sheet["topic"], counts(script["lines"])
        self.times = times(script["lines"])
        self.known = numbers(" ".join([line["text"] for line in script["lines"]] + [sheet["central_idea"], *sheet["examples"], *(concept["definition"] for concept in sheet["concepts"])]))
        self.drawer, self.drawn = drawer, {}  # What the model drew itself, by its name.
        self.library, self.missing = library, []  # What was approved of what the model drew, and what had no drawing.
        self.before, self.with_him, self.number = None, 0, 0

    def find(self, what):
        return kit.find(what, self.library)

    def drawing(self, what, said):
        """The name of a ready drawing, or parts that the model drew, or None."""
        found = self.find(what) if what else None
        if found or not what:
            return found
        if self.drawer and what not in self.drawn:
            try:
                self.drawn[what] = self.drawer(what, said)
            except ProviderError as error:
                if error.permanent:
                    raise
                self.drawn[what] = None
        if not self.drawn.get(what):
            self.missing.append((what, said))
        return self.drawn.get(what)

    def visual(self, chunk, lines):
        """The visual of the storyboard, or None if there is no drawing of anything that is talked about: then the words are shown."""
        self.number += 1
        if chunk.get("info"):
            self.before = None
            return infographic.planned(chunk, octavius(lines), lambda what: self.drawing(what, " ".join(line["text"] for line in lines)))
        shows, seen, said = chunk["shows"], octavius(lines), " ".join(line["text"] for line in lines)
        label, count = shows["label"].strip(), shows["how_many"]
        first = self.drawing(shows["what"], said)
        if not first:  # Something else that is really talked about, and never something that only looks similar.
            first = self.find(label) or spoken_of(lines)
            label = shows["label"].strip() or shows["what"][:14]
        if not first:
            first = self.find(self.topic)
            label = shows["label"].strip() or shows["what"][:14]
            if not first or first == self.before:
                self.before = None
                return None
        second = self.drawing(shows["beside"], said)
        self.before = first
        gauge = next((self.counters[line["id"]] for line in seen if line["id"] in self.counters), None)
        if count > ROWS and gauge:
            count = gauge["count"]  # One picture shows one number.
        action = HAPPENS[shows["happens"]]
        him = shows["balthazar"] and shows["place"] != "stage" and self.number > 2 and self.with_him < WITH_HIM and isinstance(first, str)  # The real thing comes first.
        if action == "burst" and not (EXPLODES.search(said) or lines[-1].get("part") == "consequence"):  # Small models let everything explode.
            action = "shake"
        if count <= ROWS and (first == self.find(self.topic) or float(count) not in self.known):
            count = 1
        drawings, things = {}, []
        for id, drawing, name in (("thing", first, label), ("other", second if count == 1 and not him else None, shows["beside_label"].strip())):
            if drawing:
                things.append({"id": id, "drawing": drawing if isinstance(drawing, str) else "own", "spot": "middle", "level": "air", "size": "huge", **({"label": name} if name else {})})
                if not isinstance(drawing, str):
                    drawings[id] = drawing
        start, last = {"ref": seen[0]["id"], "edge": "start", "word": 0}, (0, 0)
        beats = []

        def beat(action, at, **params):
            beats.append({"at": at, "action": action, "params": params})

        def moment(word):
            for place, line in enumerate(seen):
                if (found := find_word(line, word)) is not None and (place, found) > last:
                    return {"ref": line["id"], "edge": "start", "word": found}
            words = seen[-1]["text"].split()
            return {"ref": seen[-1]["id"], "edge": "start", "word": max(0, len(words) * 2 // 3 - 1)}

        if him:
            self.with_him += 1
            return self.with_balthazar(chunk, shows, first, label, action, start, moment)
        props = {"layout": "one", "place": home([each["drawing"] for each in things]) or "stage", "time": self.times.get(lines[0]["id"], "day"), "things": things, **({"drawings": drawings} if drawings else {})}
        if count > 1:
            props.update(layout="many", place="stage")
            if count <= ROWS:
                props["count"] = count
                beat("pile_up", start, thing="thing", count=count)
                if action in ("shake", "burst", "grow"):
                    beat("shake", moment(shows["moment"]), thing="thing")
            else:
                told = gauge or float(count) in self.known  # A number that nobody says is a made-up one.
                props["count"] = count
                things[0]["size"] = "small"
                beat("pile_up", start, thing="thing", **({"count": count} if told else {}))
                if action == "burst":
                    beat("burst", moment(shows["moment"]), thing="thing")
        else:
            beat("fall_in" if action == "fall_in" else "appear", start, thing="thing")
            if second:
                props["layout"] = "two"
                props["place"] = "stage"
                beat("appear", moment(shows["beside"]) if action in ("appear", "fall_in") else {**start, "word": min(2, len(seen[0]["text"].split()) - 1)}, thing="other")
            if action == "fly_to" and second:
                beat("fly_to", moment(shows["moment"]), thing="thing", to="other")
            elif action not in ("appear", "fall_in"):
                beat("shake" if action == "fly_to" else action, moment(shows["moment"]), thing="thing")
        order = {line["id"]: i for i, line in enumerate(seen)}
        beats.sort(key=lambda each: (order[each["at"]["ref"]], each["at"]["word"]))
        return {"id": "v_" + chunk["id"], "component": "scene", "surface": "main_monitor#screen", "props": props, "beats": beats}

    def with_balthazar(self, chunk, shows, drawing, label, action, start, moment):
        """A comparison in which he does something himself, such as fishing for passwords: he on the left, the thing on the right."""
        place, fishing = shows["place"], shows["place"] == "ocean"
        things = [{"id": "thing", "drawing": drawing, "spot": "right", "level": "ground" if not fishing else "sky", "size": "big", **({"label": label} if label else {})}]
        him = {"who": "balthazar", "spot": "left", "face": "excited" if action in ("tick", "grow", "fly_to") else "panicked"}
        if fishing:
            things += [{"id": "rod", "drawing": "fishing_rod", "spot": "left", "level": "ground", "size": "medium"}, {"id": "boat", "drawing": "boat", "spot": "left", "level": "ground", "size": "big"}]
            him.update(holds="rod", on="boat")
        beats = [{"at": start, "action": "appear", "params": {"thing": "thing"}}]
        beats.append({"at": moment(shows["moment"]), "action": action if action not in ("appear", "fall_in") else "shake", "params": {"thing": "thing", **({"to": "balthazar"} if action == "fly_to" else {})}})
        beats.append({"at": moment(""), "action": "act", "params": {"who": "balthazar", "how": "jump"}})
        order = beats[1]["at"]["word"] <= beats[2]["at"]["word"] or beats[1]["at"]["ref"] != beats[2]["at"]["ref"]
        return {"id": "v_" + chunk["id"], "component": "scene", "surface": "main_monitor#screen", "props": {"place": place, "time": self.times.get(chunk["line_ids"][0], "day") if chunk.get("line_ids") else "day", "cast": [him], "things": things}, "beats": beats if order else [beats[0], beats[2], beats[1]]}


def word_card(chunk, lines, terms, big_words):
    """The honest picture when there is no drawing: the name itself, in huge letters."""
    shows = chunk.get("shows")
    words = re.findall(r"[\w'-]+", (shows["label"] or shows["what"]).upper()) if shows else []
    if not words or len(words) > 2 and len(" ".join(words)) > 26 or max(map(len, words)) > 14:
        return big_words(chunk, lines, terms)
    rows = [" ".join(words)] if len(" ".join(words)) <= 9 or len(words) == 1 else [" ".join(words[:(len(words) + 1) // 2]), " ".join(words[(len(words) + 1) // 2:])]
    seen = octavius(lines)[0]
    return {"id": "v_" + chunk["id"], "component": "text", "surface": "main_monitor#screen", "props": {"lines": [{"text": row[:14], "color": color} for row, color in zip(rows, ("white", "yellow"))]},
            "beats": [{"at": {"ref": seen["id"], "edge": "start", "word": min(i, len(seen["text"].split()) - 1)}, "action": "pop", "params": {"line": i + 1}} for i in range(len(rows))]}


def drawer(ctx, minutes):
    """Lets the model draw what the kit does not have, if it may. The time for that is limited."""
    end = time.monotonic() + minutes * 60

    def draw(what, said):
        if time.monotonic() > end:
            return None
        ctx.check()
        parts = artist.draw(ctx.ask, what, said)
        if parts:
            Drawings(ctx.store).want(what, said, ctx.id, parts)
        ctx.log(f"Drew {what}." if parts else f"No good drawing of {what} came out.", {"parts": parts})
        return parts

    return draw

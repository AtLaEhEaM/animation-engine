"""How busy a picture is, measured from the compiled video and not by a model: the same video always gets the same score.

The scenes tell the compiler what they put where (`Compiler.elements`), and its clips say how that moves. For a few moments of
each shot (soon after it begins, after everything that happens, and at its end) this counts the things, words and characters
and looks for what covers what. 0 is an empty picture. Every kind of shot has its own limits, because an outburst may be loud
and an infographic may not. What is over the limit is first made simpler by rules, and only then asked for anew.
"""
import copy
from bisect import bisect_right

from ..feedback import fault

LIMITS = {"picture": (8, 60), "infographic": (10, 56), "characters": (12, 70), "diagram": (5, 60), "reaction": (0, 100)}  # Least and most.
SOON, SETTLED = 450, 750  # When something can be seen after the cut, and when it has landed after its beat, in ms.
EDGE = 80  # Before the end of a shot, in ms.
COVERED = 0.22  # So much of a name, a face or a thing may be hidden.
HIDDEN = 0.6  # From here on a covering is a mistake whatever the score is.


def kind_of(shot, visual):
    if shot["stage"] in ("studio", "spotlight", "shock", "panic"):
        return "reaction"
    if visual["component"] != "scene":
        return "diagram"
    layout = visual["props"].get("layout")
    return "infographic" if layout in ("steps", "comparison", "facts") else "picture" if layout else "characters"


class Film:
    """What the clips make of the objects at any moment."""

    def __init__(self, compiler):
        self.c, self.objects, self.clips = compiler, {each["id"]: each for each in compiler.objects}, {}
        for clip in compiler.clips:
            if clip.get("property") in ("position", "scale", "opacity", "visible") and "target" in clip:
                start = clip["start_ms"] if "start_ms" in clip else compiler.time(clip["start_ref"])
                self.clips.setdefault((clip["target"], clip["property"]), []).append((start, clip))
        for each in self.clips.values():
            each.sort(key=lambda pair: pair[0])

    def value(self, id, property, ms, rest):
        clips = self.clips.get((id, property), [])
        number = bisect_right([start for start, _ in clips], ms) - 1
        if number < 0:
            return rest
        start, clip = clips[number]
        if clip["type"] == "set":
            return clip["value"]
        if clip["type"] == "tween":
            share = min(1, (ms - start) / max(1, clip["duration_ms"]))
            first = clip["from"] if "from" in clip else self.value(id, property, start - 1, rest)
            return self.between(first, clip["to"], share)
        rows, past = clip["keys"], ms - start
        for a, b in zip(rows, rows[1:]):
            if past < b["offset_ms"]:
                return self.between(a["value"], b["value"], (past - a["offset_ms"]) / max(1, b["offset_ms"] - a["offset_ms"]))
        return rows[-1]["value"]

    @staticmethod
    def between(a, b, share):
        if isinstance(a, (list, tuple)):
            return [x + (y - x) * share for x, y in zip(a, b)]
        return a + (b - a) * share if not isinstance(a, bool) else a

    def there(self, id, ms):
        """Position and scale of an object in the picture, or None if it cannot be seen."""
        x = y = 0
        scale = [1, 1]
        while id:
            each = self.objects[id]
            if self.value(id, "opacity", ms, each.get("opacity", 1)) < 0.3 or self.value(id, "visible", ms, True) is False:
                return None
            place = each.get("transform", {})
            at, k = self.value(id, "position", ms, place.get("position", [0, 0])), self.value(id, "scale", ms, place.get("scale", [1, 1]))
            x, y, scale = at[0] + x * k[0], at[1] + y * k[1], [scale[0] * abs(k[0]), scale[1] * abs(k[1])]
            id = each.get("parent")
        return x, y, scale

    def seen(self, stage, ms):
        """Everything on this stage at this moment, with its box."""
        out = []
        for each in self.c.elements:
            if each["stage"] in (stage, None):
                found = self.there(each["id"], ms)
                if found:
                    x, y, (across, up) = found
                    wide, high = each["wide"] * across, each["high"] * up
                    middle = (x + each.get("aside", 0) * across, y + each.get("lift", 0) * up)
                    out.append({**each, "box": (middle[0] - wide / 2, middle[1] - high / 2, middle[0] + wide / 2, middle[1] + high / 2)})
        return out


def share(a, b):
    """How much of box a lies under box b."""
    wide, high = min(a[2], b[2]) - max(a[0], b[0]), min(a[3], b[3]) - max(a[1], b[1])
    return max(0, wide) * max(0, high) / max(1, (a[2] - a[0]) * (a[3] - a[1])) if wide > 0 and high > 0 else 0


def moment(elements, size):
    """The score of one moment, and why."""
    width, height = size
    groups = {}
    for each in elements:
        groups.setdefault((each["kind"], each["of"]), []).append(each)
    of_kind = lambda kind: [key for key in groups if key[0] == kind]
    copies = sum(min(12, len(groups[key]) - 1) for key in of_kind("thing"))
    out = [(9 * len(of_kind("thing")), "things"), (1.2 * copies, "copies"), (6 * len(of_kind("words")), "words"), (13 * len(of_kind("character")), "characters"), (9 * len(of_kind("card")), "cards"), (8 * len(of_kind("panel")), "the counter")]
    hidden = []
    for each in elements:
        if each["kind"] not in ("words", "face", "panel"):
            continue
        for other in elements:
            if other["of"] == each["of"] or other["kind"] == "face" or other["kind"] == "character" or each["kind"] == "panel" and other["kind"] != "words" or other["kind"] == "thing" and each["kind"] == "face" and other.get("behind"):
                continue
            if other["kind"] == "thing" and each["kind"] == "words" and other.get("behind"):
                continue
            covered = share(each["box"], other["box"])
            if covered > COVERED:
                hidden.append((covered, each, other))
    worst = {}
    for covered, each, other in hidden:  # Each is hidden once, however many lie over it.
        if covered > worst.get(each["id"], (0,))[0]:
            worst[each["id"]] = (covered, each, other)
    out.append((sum(28 * covered for covered, *_ in worst.values()), "overlaps"))
    filled = max((min(1, (min(width, each["box"][2]) - max(0, each["box"][0])) / width) * min(1, (min(height, each["box"][3]) - max(0, each["box"][1])) / height) for each in elements if each["kind"] != "panel"), default=0)
    return round(sum(points for points, _ in out)), [(points, why) for points, why in out if points], filled, sorted(worst.values(), key=lambda pair: -pair[0])


def amount(visual):
    """The score of a diagram: how much there is to read."""
    def leaves(value):
        return sum(map(leaves, value.values())) if isinstance(value, dict) else sum(map(leaves, value)) if isinstance(value, list) else 1 if isinstance(value, (str, int, float)) and not isinstance(value, bool) else 0
    props = visual["props"]
    if "source" in props:
        return 8 + 5 * len([row for row in props["source"].split("\n") if row.strip()])
    many = next((props[name] for name in ("rows", "nodes", "items", "cells", "values", "bars", "data", "lines") if isinstance(props.get(name), list)), [])
    return 8 + round((3.2 if props.get("rows") else 6) * (leaves(many) if props.get("rows") else len(many)))


def measure(compiler, chunk):
    """The score of each shot of a chunk: {shot, kind, score, at_ms, why, hidden, empty}."""
    film, visuals, out = Film(compiler), {visual["id"]: visual for visual in chunk["visuals"]}, []
    size = (1080, 1920) if compiler.tall else (1920, 1080)
    mine = {shot["id"]: shot for shot in chunk["shots"]}
    for cut, stop in zip(compiler.cuts, [each["start_ms"] for each in compiler.cuts[1:]] + [compiler.end]):
        shot = mine.get(cut["id"])
        if not shot:
            continue
        visual = visuals.get(shot["stage"])
        kind = kind_of(shot, visual)
        if kind == "reaction" or visual["component"] != "scene":
            score = 20 if kind == "reaction" else amount(visual)
            out.append({"shot": shot["id"], "kind": kind, "score": score, "at_ms": cut["start_ms"], "why": [], "hidden": [], "empty": False})
            continue
        begin = cut["start_ms"]
        times = {min(begin + SOON, stop - EDGE), stop - EDGE} | {at for beat in visual["beats"] if begin <= (at := compiler.time(beat["at"]) + SETTLED) < stop - EDGE}
        looks = [(ms, *moment(film.seen(cut["stage"], ms), size)) for ms in sorted(times)]
        ms, score, why, _, hidden = max(looks, key=lambda look: look[1])
        bare = next((look for look in looks if look[3] < 0.02), None)  # Next to nothing is there.
        out.append({"shot": shot["id"], "kind": kind, "score": 0 if bare else score, "at_ms": bare[0] if bare else ms, "why": why, "hidden": [] if bare else hidden, "empty": bool(bare)})
    return out


def wrong(shots):
    """The shots outside their limits."""
    return [each for each in shots if not LIMITS[each["kind"]][0] <= each["score"] <= LIMITS[each["kind"]][1] or each["empty"] or any(covered > HIDDEN for covered, *_ in each["hidden"])]


def off_by(shots):
    """How far from good all of it is."""
    return sum(max(0, each["score"] - LIMITS[each["kind"]][1]) + 60 * each["empty"] + sum(20 * covered for covered, *_ in each["hidden"] if covered > HIDDEN) for each in wrong(shots))


def simpler(visual, bad):
    """Pictures that are a little simpler than this one, the least loss first."""
    if visual["component"] != "scene":
        return
    props, beats = visual["props"], visual["beats"]
    acting = [beat.get("params", {}).get("thing") for beat in beats]

    def made(change):
        other = copy.deepcopy(visual)
        change(other)
        used = {thing["id"] for thing in other["props"]["things"]}
        other["beats"] = [beat for beat in other["beats"] if beat.get("params", {}).get("thing") in used | {None} and beat.get("params", {}).get("to") in used | {None, "balthazar", "octopus", *("far_left", "left", "middle", "right", "far_right")}]
        return other if other["beats"] and other["props"]["things"] else None

    if any(each["empty"] for each in bad) and beats:  # Something is there from the first moment.
        def sooner(other):
            other["beats"][0]["at"] = {**{key: value for key, value in other["beats"][0]["at"].items() if key != "offset_ms"}, "word": 0}
        yield made(sooner)
    if props.get("layout") in ("steps", "comparison", "facts"):
        if props["layout"] != "comparison" and len(props["things"]) > 2:
            yield made(lambda other: other["props"]["things"].pop())
        return
    for number, beat in enumerate(beats):  # Words that jump in, and things that get larger, cover the others.
        if beat["action"] in ("write", "grow"):
            yield made(lambda other, number=number: other["beats"].pop(number))
    held = {each.get(key) for each in props.get("cast", []) for key in ("holds", "on")}
    for thing in sorted(props["things"], key=lambda thing: acting.count(thing["id"])):
        if thing.get("label") and len(props["things"]) > 1:
            yield made(lambda other, id=thing["id"]: next(each for each in other["props"]["things"] if each["id"] == id).pop("label", None))
    for thing in sorted(props["things"], key=lambda thing: acting.count(thing["id"])):
        if len(props["things"]) > 1 and thing["id"] not in held:
            def without(other, id=thing["id"]):
                other["props"]["things"] = [each for each in other["props"]["things"] if each["id"] != id]
                if other["props"].get("layout") == "two":
                    other["props"]["layout"] = "one"
            yield made(without)
    if len(props.get("cast", [])) > 1:
        def alone(other):
            other["props"]["cast"] = [each for each in other["props"]["cast"] if each["who"] == "balthazar"] or other["props"]["cast"][:1]
            other["beats"] = [beat for beat in other["beats"] if beat.get("params", {}).get("who") in (None, other["props"]["cast"][0]["who"])]
        yield made(alone)


def settle(visual, look, steps=8):
    """Makes a picture simpler until it is within its limits. `look` returns the scores of the shots with a picture in it.
    Returns the best picture and its scores; what is still wrong with it is for the model."""
    shots = look(visual)
    for _ in range(steps):
        bad = wrong(shots)
        if not bad:
            break
        best = None
        for other in simpler(visual, bad):
            if not other:
                continue
            found = look(other)
            if off_by(found) < (off_by(best[1]) if best else off_by(shots)):
                best = other, found
                if not wrong(found):
                    break
        if not best:
            break
        visual, shots = best
    return visual, shots


def summary(shots):
    """One line for the log: the busiest moment of each kind."""
    return ", ".join(f"{kind} {min(each['score'] for each in shots if each['kind'] == kind)} to {max(each['score'] for each in shots if each['kind'] == kind)} (allowed {least} to {most})" for kind, (least, most) in LIMITS.items() if kind != "reaction" and any(each["kind"] == kind for each in shots))


def told(chunk, bad):
    """What is wrong, in words for the model."""
    out = []
    for each in bad:
        least, most = LIMITS[each["kind"]]
        if each["empty"]:
            out.append(fault("the picture is nearly empty", chunk=chunk, shot=each["shot"], at_ms=each["at_ms"], fix="name one large thing that is there from the start"))
            continue
        covered = ", ".join(f"{b['of']} covers {a['of']}" for _, a, b in each["hidden"][:2])
        out.append(fault(f"the picture is too full{f': {covered}' if covered else ''}", chunk=chunk, shot=each["shot"], at_ms=each["at_ms"], measured=f"{each['score']} points, from " + ", ".join(why for _, why in sorted(each["why"], reverse=True)[:3]), allowed=f"{least} to {most}", fix="show one thing only, without a second one" if each["kind"] != "diagram" else "use fewer items and shorter texts"))
    return out

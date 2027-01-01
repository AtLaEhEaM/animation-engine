"""Chooses the colours of a video and what moves behind each picture.

The model picks a scheme that fits the topic. Code makes all the colours from its four, in which every text can be
read: it keeps their hue, and makes them darker or lighter until the contrast is right.
"""
import colorsys, random

from ..pipeline.places import PLACES
from . import many, obj, one_of
from .subject import programming

PATTERNS = {"waves": "rolling hills, calm: explanations, flows, memory", "lines": "streaks that shoot past: speed, races, hurry", "rays": "a turning sunburst: the big idea, a punch line, a winner",
            "dots": "drifting comic dots: funny parts, simple lists", "grid": "a floor that rushes closer: numbers, charts, space, games", "code": "falling zeros and ones: source code, computers, data"}
WHITE, INK = "#FFFFFF", "#17131C"
# Wall, stage, accent and second of ready schemes. Small models give every topic the same red and teal when they write
# colours themselves (72 answers of Qwen3 8B for 12 topics), so they choose a feeling, out of a few that were not used lately.
SCHEMES = {
    "night city": ("#9CC5B8", "#1B1F5E", "#4CC9F0", "#FFD23F"), "candy shop": ("#F2A48E", "#5A1259", "#FF7AC6", "#FFE066"), "deep ocean": ("#8FB8E8", "#06415A", "#2EE6A6", "#FF9F45"),
    "magic show": ("#E9C6E0", "#3B1470", "#C08BFF", "#FFD23F"), "jungle": ("#A8D08D", "#0F4A33", "#C6F03C", "#FF8FA3"), "volcano": ("#F0B08A", "#6B1420", "#FF8A3D", "#FFE45C"),
    "old library": ("#A9C9A4", "#5A2E12", "#FFB84D", "#7FE0D0"), "arcade": ("#8FD6D0", "#4A0F5E", "#FF5FA8", "#5CF2E3"), "ice cave": ("#A9D6F0", "#0E3A6B", "#7DE8FF", "#FF9EC4"),
    "desert sunset": ("#8EC6C6", "#7A2A3C", "#FFA94D", "#FFE27A"), "alien planet": ("#C3B8F0", "#0B4A4A", "#7CFF9B", "#FF7AE0"), "circus": ("#8CC4E8", "#7A1230", "#FFD23F", "#6BE4FF"),
    "spaceship": ("#B7C4F2", "#22145C", "#FF9452", "#6CF0FF"), "lemonade stand": ("#8ED1A8", "#14506B", "#FFE14D", "#FF8A7A"), "haunted house": ("#B9A6DB", "#2A0F4A", "#8DFF6B", "#FF9F45"),
    "cherry blossom": ("#F2B8C6", "#5B1746", "#FFA3C4", "#8DEBC0")}
OFFERED = 6
COMPUTING = {"server_room", "inside_computer"}  # Places that only fit computers.

# ---- Colours ----

def rgb(color):
    return [int(color[i:i + 2], 16) / 255 for i in (1, 3, 5)]


def text_of(parts):
    return "#" + "".join(f"{round(max(0, min(1, part)) * 255):02X}" for part in parts)


def light(color):
    return sum(weight * (part / 12.92 if part <= 0.04045 else ((part + 0.055) / 1.055) ** 2.4) for weight, part in zip((0.2126, 0.7152, 0.0722), rgb(color)))


def contrast(one, other):
    a, b = sorted((light(one), light(other)), reverse=True)
    return (a + 0.05) / (b + 0.05)


def mix(one, other, share):
    return text_of(a + (b - a) * share for a, b in zip(rgb(one), rgb(other)))


def hsv(color):
    return colorsys.rgb_to_hsv(*rgb(color))


def from_hsv(hue, saturation, value):
    return text_of(colorsys.hsv_to_rgb(hue % 1, max(0, min(1, saturation)), max(0, min(1, value))))


def apart(one, other):
    """The distance of two hues, from 0 to 0.5."""
    away = abs(one - other) % 1
    return min(away, 1 - away)


def dark(hue, saturation, least):
    """The lightest colour of this hue on which white has a contrast of `least`."""
    return next(color for color in (from_hsv(hue, saturation, value / 100) for value in range(100, -1, -1)) if contrast(color, WHITE) >= least)


def bright(color, against, least):
    """The colour, made strong, and lighter until it can be read on `against`."""
    hue, saturation, _ = hsv(color)
    color = from_hsv(hue, max(saturation, 0.55), 1)
    return next(each for each in (mix(color, WHITE, share / 50) for share in range(51)) if contrast(each, against) >= least)


def scheme(wall, stage, accent, second):
    """All colours that a project can set, from four."""
    hue, saturation, _ = hsv(stage)
    if saturation < 0.15:  # A grey stage is what this is meant to end.
        hue = hsv(accent)[0] + 0.5
    saturation = max(0.65, min(0.9, saturation))
    background, pattern, pattern_2 = dark(hue, saturation, 13), dark(hue + 0.015, saturation, 9.5), dark(hue + 0.045, saturation, 7)
    accent, second = bright(accent, pattern_2, 3.6), bright(second, pattern_2, 3.6)
    if apart(hsv(accent)[0], hsv(second)[0]) < 0.09:
        second = bright(from_hsv(hsv(accent)[0] + 0.42, 0.8, 1), pattern_2, 3.6)
    wall_hue, wall_saturation, _ = hsv(wall)
    wall_saturation = max(0.18, min(0.5, wall_saturation))
    if 0.08 < wall_hue < 0.18:  # Lord Octavius is yellow, and must not vanish.
        wall_saturation = min(wall_saturation, 0.28)
    wall = next(color for color in (from_hsv(wall_hue, wall_saturation, value / 100) for value in range(60, 101)) if light(color) >= 0.42 or color == from_hsv(wall_hue, wall_saturation, 1))
    warm = apart(wall_hue, 0.07) < 0.06 and wall_saturation > 0.28  # A wooden floor under a wooden wall.
    floor = "#8C7AA8" if warm else "#C98F56"
    return {"background": background, "panel": dark(hue + 0.01, saturation, 11), "line": from_hsv(hue + 0.03, saturation * 0.6, 0.75), "text": WHITE, "muted": from_hsv(hue + 0.03, 0.14, 0.98), "accent": accent, "warn": second,
            "ok": bright("#3DDC97", pattern_2, 3), "danger": bright("#FF5D5D", pattern_2, 3), "pattern": pattern, "pattern_2": pattern_2, "wall": wall, "wall_shade": mix(wall, from_hsv(wall_hue, 0.6, 0.25), 0.3),
            "floor": floor, "floor_shade": mix(floor, INK, 0.35), "wood": "#5E4A7D" if warm else "#8A5432", "ink": INK}


def neighbour(stage):
    """A second background, so that not every picture has the same: the colour behind, and the two of its pattern."""
    hue, saturation, _ = hsv(stage)
    saturation = max(0.65, min(0.9, saturation))
    hue += 0.12 if 0.05 < hue < 0.8 else -0.12
    return [dark(hue, saturation, 12), dark(hue + 0.015, saturation, 9), dark(hue + 0.045, saturation, 7)]


# ---- The look of a video ----

def made(name, mood, backgrounds, story, places):
    return {"places": list(dict.fromkeys(places))[:2], "scheme": name, "mood": mood, "colors": scheme(*SCHEMES[name]), "neighbour": neighbour(SCHEMES[name][1]), "backgrounds": various(backgrounds, story)}


def offered(script, recent=()):
    """Some schemes to choose from, in an order that depends on the title. Those of the last videos are left out."""
    chance = random.Random(script["title"])
    names = [name for name in SCHEMES if name not in recent] or list(SCHEMES)
    return chance.sample(names, min(OFFERED, len(names)))


def fallback(script, story, recent=(), wanted=None):
    """A look without a model. The same title always gets the same."""
    fitting = {"code.window": "code", "code.terminal": "code", "diagram.chart": "grid", "text": "rays", "diagram.steps": "dots", "diagram.table": "dots", "data.array": "lines"}
    name = wanted or offered(script, recent)[0]
    rooms = [room for room in PLACES if room not in COMPUTING or programming(script["central_idea"])]
    return made(name, name, [fitting.get(chunk["required_components"][0], "waves") for chunk in story["chunks"]], story, random.Random(script["title"]).sample(rooms, 2))


def various(names, story):
    """No two pictures in a row have the same background, but one that goes on keeps its own."""
    out = []
    for name, chunk in zip(names, story["chunks"]):
        if out and chunk["camera_note"].startswith("goes on"):
            name = out[-1]
        elif out and name == out[-1]:
            name = min((each for each in PATTERNS if each != out[-1]), key=lambda each: (out.count(each), list(PATTERNS).index(each)))
        out.append(name)
    return out


def look(ask, script, story, recent=(), topic="", wanted=None):
    """`wanted` is the scheme that a person chose."""
    technical = programming(f"{topic} {script['central_idea']}")
    names, patterns = offered(script, recent), [name for name in PATTERNS if technical or name != "code"]
    random.Random(script["title"]).shuffle(patterns)  # Small models like to go through a list from the top.
    rooms = [name for name in PLACES if technical or name not in COMPUTING]
    random.Random(script["title"] + " places").shuffle(rooms)
    parts = "\n".join(f"{i}. {chunk['visual_concept']}" for i, chunk in enumerate(story["chunks"], 1))
    prompt = f"""Choose the look of a short cartoon video called "{script['title']}". It is about: {script['central_idea']}

- source: one real thing or place that this topic feels like, such as a traffic jam for a deadlock, in at most six words
- mood: how it feels, in one to three words
- scheme: the colours that fit both best. One of: {", ".join(names)}.

Choose the two places where the two characters talk about it, the one that fits best first:
{chr(10).join(f"- {name}: {PLACES[name]['about']}" for name in rooms)}

Then choose what moves behind each picture:
{chr(10).join(f"- {name}: {PATTERNS[name]}" for name in patterns)}
The pictures:
{parts}
Give backgrounds in this order, and use at least three different ones."""
    count, short = len(story["chunks"]), {"type": "string", "minLength": 1, "maxLength": 60}
    answer = ask("art director", prompt, obj(source=short, mood=short, scheme=one_of(names), places=many(one_of(rooms), 2, 2), backgrounds=many(one_of(patterns), count, count)), "You are an art director for lively cartoons.")
    return made(wanted or answer["scheme"], answer["mood"], answer["backgrounds"], story, answer["places"])

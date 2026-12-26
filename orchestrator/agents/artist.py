"""Draws things that are not in the kit: the model says what sits where on what, code finds the numbers, looks at the result
and says what is wrong. Only for models that draw well (llm.own_drawings in the settings), because a bad drawing is worse
than the word itself.
"""
import json, math, random

from ..documents import slug
from ..feedback import block, fault
from ..pictures.shapes import COLORS, SHAPES, extent
from ..providers import ProviderError
from . import many, obj, one_of, text

GRID = 100
HEIGHTS = {"above": None, "upper": -0.25, "middle": 0, "lower": 0.25, "below": None}
SIDES = {"far_left": (-1,), "left": (-0.25,), "middle": (0,), "right": (0.25,), "far_right": (1,), "both": (-0.25, 0.25), "both_far": (-1, 1)}
PLANS = {  # How a small model draws well: it says what sits where on what, and code finds the numbers.
    "a snail": [("body", "", "middle", "middle", 100, 30, "pill", "tan", 0, False), ("shell", "body", "above", "middle", 70, 210, "circle", "brown", 0, False), ("inner shell", "shell", "middle", "middle", 55, 55, "ring", "dark_brown", 0, False),
                ("head", "body", "above", "far_right", 28, 95, "circle", "tan", 0, False), ("feeler", "head", "above", "both", 14, 80, "stick", "tan", 15, True), ("eye", "head", "upper", "both", 28, 30, "circle", "black", 0, False), ("mouth", "head", "lower", "middle", 45, 20, "smile", "black", 0, False)],
    "a toaster with two slices": [("case", "", "middle", "middle", 100, 66, "round_box", "silver", 0, False), ("slice", "case", "above", "both", 34, 60, "round_box", "tan", 0, True), ("lever", "case", "middle", "far_right", 10, 30, "box", "black", 0, False),
                ("button", "case", "lower", "left", 14, 21, "circle", "red", 0, False), ("foot", "case", "below", "both", 16, 14, "box", "black", 0, True)]}
KEYS = ("name", "on", "height", "side", "w", "h", "shape", "color", "lean", "behind")


def plan_schema():
    number = lambda low, high: {"type": "integer", "minimum": low, "maximum": high}
    return obj(parts=many(obj(name=text(20), on=text(20, 0), height=one_of(HEIGHTS), side=one_of(SIDES), w=number(3, 300), h=number(3, 300), shape=one_of(SHAPES), color=one_of(COLORS), lean=number(-90, 90), behind={"type": "boolean"}), 4, 12))


def build(plan):
    """The parts of a drawing on the grid of 100, from what sits where on what."""
    known, order = {}, []  # The boxes by name, and the parts from the back to the front.
    for number, part in enumerate(plan):
        name, on = slug(part["name"]), slug(part["on"]) if part["on"] else ""
        parents = known.get(on) or (known[next(iter(known))] if number else [(50.0, 50.0, 100.0, 100.0, 1)])
        mine = []
        for x, y, width, height, flip in parents[:2]:
            w, h = (width * part["w"] / 100, height * part["h"] / 100) if number else (part["w"], part["h"])
            if part["shape"] in ("circle", "ring", "gear", "star", "spiky", "heart") and number and part["on"]:  # Round things stay round, whatever they sit on.
                w = h = math.sqrt(w * h)
            for share in SIDES[part["side"]] if number else (0,):
                share *= flip
                outside = part["height"] in ("above", "below")
                dx = share * width if abs(share) < 1 else math.copysign(width * 0.42 if outside else width / 2 + w * 0.32, share)
                dy = HEIGHTS[part["height"]] * height if not outside else (height / 2 + h * 0.3) * (-1 if part["height"] == "above" else 1)
                if not number:
                    dx = dy = 0
                side = -1 if share < 0 and part["side"] in ("both", "both_far") else 1
                mine.append((x + dx, y + dy, w, h, side))
        made = [{"shape": part["shape"], "x": x, "y": y, "w": w, "h": h, "color": part["color"], **({"turn": part["lean"] * side} if part["lean"] else {})} for x, y, w, h, side in mine]
        known.setdefault(name, mine)
        order = made + order if part["behind"] else order + made
    boxes = [extent(part) for part in order]
    left, top, right, bottom = (f(box[i] for box in boxes) for i, f in enumerate((min, min, max, max)))
    k = 100 / max(right - left, bottom - top, 1)
    out = []
    for part in order:
        out.append({**part, "x": round((part["x"] - (left + right) / 2) * k + 50, 1), "y": round((part["y"] - (top + bottom) / 2) * k + 50, 1), "w": round(max(1, part["w"] * k), 1), "h": round(max(1, part["h"] * k), 1)})
    return out


def letters(count):
    return "ABCDEFGHIJKLMNOPQRSTUVWXYZ"[:count]


def inside(part, x, y):
    turn = math.radians(-part.get("turn", 0))
    dx, dy = x - part["x"], y - part["y"]
    u, v = (dx * math.cos(turn) - dy * math.sin(turn)) / part["w"] * 2, (dx * math.sin(turn) + dy * math.cos(turn)) / part["h"] * 2
    if abs(u) > 1 or abs(v) > 1:
        return False
    shape = part["shape"]
    if shape in ("circle", "drop", "cloud", "leaf", "hexagon", "heart", "gear", "spiky", "star", "flame"):
        return u * u + v * v <= 1
    if shape == "ring":
        return 0.6 <= u * u + v * v <= 1
    if shape == "arc":
        return 0.6 <= u * u + ((v - 1) / 2) ** 2 <= 1
    if shape == "smile":
        return 0.6 <= u * u + ((v + 1) / 2) ** 2 <= 1
    if shape == "triangle":
        return abs(u) <= (v + 1) / 2
    if shape == "diamond":
        return abs(u) + abs(v) <= 1
    if shape in ("half_circle", "arch", "ragged"):
        return u * u + ((v - 1) / 2) ** 2 <= 1
    if shape == "bowl":
        return u * u + ((v + 1) / 2) ** 2 <= 1
    return True


def as_letters(parts, columns=50, rows=25):
    """The drawing as text: each letter is the part that is seen there."""
    out = []
    for row in range(rows):
        y = (row + 0.5) * GRID / rows
        out.append("".join(next((name for name, part in reversed(list(zip(letters(len(parts)), parts))) if inside(part, (column + 0.5) * GRID / columns, y)), ".") for column in range(columns)))
    return "\n".join(out)


def flaws(parts):
    """What code can see: parts that hang in the air, parts that nobody sees, and parts outside the grid."""
    out, names = [], letters(len(parts))
    boxes = [extent(part) for part in parts]
    called = lambda i: f"part {names[i]} ({parts[i]['color']} {parts[i]['shape']})"
    gap = lambda a, b: max(a[0] - b[2], b[0] - a[2], a[1] - b[3], b[1] - a[3], 0)
    more = True
    largest = max(range(len(parts)), key=lambda i: parts[i]["w"] * parts[i]["h"])
    group = {largest}
    while more:
        more = {i for i in range(len(parts)) if i not in group and any(gap(boxes[i], boxes[j]) <= 1 for j in group)}
        group |= more
    for i in range(len(parts)):
        if i not in group:
            near = min(group, key=lambda j: gap(boxes[i], boxes[j]))
            dx, dy = parts[near]["x"] - parts[i]["x"], parts[near]["y"] - parts[i]["y"]
            way = ("right" if dx > 0 else "left") if abs(dx) > abs(dy) else ("down" if dy > 0 else "up")
            out.append(fault(f"{called(i)} touches nothing", measured=f"{gap(boxes[i], boxes[near]):.0f} away from {called(near)}", fix=f"move it {way}, or make it longer"))
    seen = as_letters(parts, 100, 50)
    for i, part in enumerate(parts):
        if names[i] not in seen and part["w"] * part["h"] >= 16 and min(part["w"], part["h"]) >= 3:
            over = next((j for j in range(len(parts) - 1, i, -1) if inside(parts[j], part["x"], part["y"])), None)
            out.append(fault(f"{called(i)} cannot be seen", measured="it lies under " + called(over) if over is not None else "it lies outside the grid", fix="put it later in the list, because later parts cover earlier ones" if over is not None else "move it into 0 to 100"))
    if len({part["color"] for part in parts}) < 2:
        out.append(fault("everything has the same colour", fix="use two to four colours"))
    left, top, right, bottom = (f(box[i] for box in boxes) for i, f in enumerate((min, min, max, max)))
    if max(right - left, bottom - top) < 45:
        out.append(fault("the drawing is tiny", measured=f"{right - left:.0f} x {bottom - top:.0f}", allowed="about 90 on the longer side"))
    return out


def draw(ask, looks, picture, think=True):
    """The parts of a thing that is not in the kit, or None if no good drawing came out."""
    example = lambda plan: json.dumps([dict(zip(KEYS, part)) for part in plan])
    prompt = f"""Draw this for a cartoon: {looks}
It belongs to a video in which this is said: {picture}

You build it from simple parts, like a toy. The first part is the body, the largest one. Every other part sits on a part before it.
- name: what the part is. on: the name of the part it sits on, empty for the first.
- height: above (stands on top of it), upper, middle, lower (on its face), or below (hangs under it).
- side: left, middle, right, or both (a pair, such as eyes, ears or feet: give it once). far_left, far_right and both_far stick out at the sides, such as arms, wings or handles.
- w, h: width and height in percent of the part it sits on. The first part has w and h of up to 100.
- shape: {", ".join(SHAPES)}. A stick is a bar with round ends. half_circle, triangle and arch have their flat side down, bowl has it up. ring, arc, hook, squiggle and smile are lines.
- color: {", ".join(COLORS)}.
- lean: degrees, usually 0. Of a pair, the left one leans the other way.
- behind: true if the part is behind the body, such as a tail or feet.
Outlines and shading come by themselves. No letters.

Two good drawings of other things:
a snail: {example(PLANS["a snail"])}
a toaster with two slices: {example(PLANS["a toaster with two slices"])}

Which two or three things make {looks.split(",")[0]} recognisable at once? Make those large, in the colours that everybody expects. Animals and people have a head with eyes. Use 6 to 12 parts."""
    system, mistakes, last = "You draw clear, funny cartoon things from simple shapes.", None, None
    for turn in range(3):
        try:
            last = ask("prop artist", prompt + (block(mistakes, last) if mistakes else ""), plan_schema(), system, think=think and not turn)
        except ProviderError as error:
            if error.permanent:
                raise
            mistakes, last = getattr(error, "faults", None) or [str(error)], None
            continue
        parts = build(last["parts"])
        mistakes = flaws(parts)
        if not mistakes:
            return parts
    return None


def recognised(ask, name, parts):
    """Whether the model knows what a drawing shows without being told, and what it said about it. It sees no picture, only
    the shapes and where they are. To rule out luck it has to be right twice, each time among other things."""
    from ..pictures.props import PROPS
    chance = random.Random(name)
    legend = "\n".join(f"{letter}: {part['color']} {part['shape']}, {part['w']:.0f} wide, {part['h']:.0f} high, its middle at {part['x']:.0f} from the left and {part['y']:.0f} from the top" for letter, part in zip(letters(len(parts)), parts))
    for _ in range(2):
        choices = [name, *chance.sample(sorted(each.replace("_", " ") for each in PROPS), 5)]
        chance.shuffle(choices)
        answer = ask("drawing judge", f"""A cartoon drawing is made of simple shapes on a grid of 100 x 100, from the back to the front:
{legend}

The same drawing as letters, each letter where that shape is seen:
{as_letters(parts)}

What does it show? One of these: {", ".join(choices)}. Say "none of them" if it could be anything.
- why: the shapes that tell you, in one short sentence.""", obj(why=text(160), shows=one_of([*choices, "none of them"])), "You judge drawings strictly. A viewer has to recognise the thing in one second.")
        if answer["shows"] != name:
            return False, "The model could not tell what it is." if answer["shows"] == "none of them" else f"The model took it for: {answer['shows']}."
    return True, f"The model recognised it: {answer['why']}"

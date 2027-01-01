"""Simple shapes with ink outlines and a shaded edge. A drawing is a list of parts on a grid; code makes the lines."""
import math, re

INK = "#17131C"
COLORS = {"red": "#D8483F", "orange": "#F08A3C", "yellow": "#F6CB45", "green": "#5FB36B", "dark_green": "#2F6E4E", "teal": "#3FA7A0", "blue": "#4B8FD4", "navy": "#2C3F7A", "purple": "#8A5CC9", "pink": "#F08FB4",
          "brown": "#96603A", "dark_brown": "#5F3B26", "tan": "#D9AE77", "skin": "#E3B18B", "cream": "#F7EBCF", "white": "#FBF7EA", "silver": "#B9C3CF", "grey": "#7E8794", "dark_grey": "#474C5A", "black": "#26222E", "gold": "#E7AE2F"}


def rounded(count, radius, turn=0.0):
    """Corners of a regular shape, on a grid of 100."""
    return [(50 + radius * math.sin(turn + 2 * math.pi * i / count), 50 - radius * math.cos(turn + 2 * math.pi * i / count)) for i in range(count)]


def corners(points):
    return "M " + " L ".join(f"{x:.4g} {y:.4g}" for x, y in points) + " Z"


def gear(teeth=8):
    out = []
    for i in range(teeth):
        for share, radius in ((-0.32, 37), (-0.2, 50), (0.2, 50), (0.32, 37)):
            angle = 2 * math.pi * (i + share) / teeth
            out.append((50 + radius * math.sin(angle), 50 - radius * math.cos(angle)))
    return corners(out)


def star(points, inner):
    return corners([p for i in range(points) for p in (rounded(points, 50)[i], rounded(points, inner, math.pi / points)[i])])


CIRCLE = "M 0 50 C 0 22.4 22.4 0 50 0 C 77.6 0 100 22.4 100 50 C 100 77.6 77.6 100 50 100 C 22.4 100 0 77.6 0 50 Z"
PATHS = {  # On a grid of 100 x 100, stretched to the size of the part.
    "circle": CIRCLE,
    "half_circle": "M 0 100 C 0 44 22 0 50 0 C 78 0 100 44 100 100 Z",
    "triangle": "M 50 0 L 100 100 L 0 100 Z",
    "trapezoid": "M 22 0 L 78 0 L 100 100 L 0 100 Z",
    "arch": "M 0 100 L 0 46 C 0 16 22 0 50 0 C 78 0 100 16 100 46 L 100 100 Z",
    "ragged": "M 0 100 L 0 46 C 0 16 22 0 50 0 C 78 0 100 16 100 46 L 100 100 L 83 86 L 66 100 L 50 86 L 33 100 L 16 86 Z",
    "bowl": "M 0 0 L 100 0 C 100 60 82 100 50 100 C 18 100 0 60 0 0 Z",
    "diamond": "M 50 0 L 100 50 L 50 100 L 0 50 Z",
    "hexagon": corners(rounded(6, 50)),
    "star": star(5, 22),
    "spiky": star(11, 33),
    "heart": "M 50 100 C 20 74 0 54 0 28 C 0 8 14 0 26 0 C 38 0 47 8 50 20 C 53 8 62 0 74 0 C 86 0 100 8 100 28 C 100 54 80 74 50 100 Z",
    "drop": "M 50 0 C 58 24 92 46 92 68 C 92 88 74 100 50 100 C 26 100 8 88 8 68 C 8 46 42 24 50 0 Z",
    "flame": "M 52 0 C 58 20 88 34 92 62 C 95 86 74 100 50 100 C 26 100 5 86 8 62 C 10 48 20 42 24 26 C 32 34 34 40 36 46 C 46 34 52 18 52 0 Z",
    "cloud": "M 18 100 C 4 100 0 84 2 72 C 4 58 14 52 22 54 C 20 32 34 16 50 18 C 60 0 84 6 84 32 C 96 34 102 50 100 70 C 98 90 92 100 82 100 Z",
    "leaf": "M 0 50 C 20 10 70 0 100 50 C 70 100 20 90 0 50 Z",
    "moon": "M 70 0 C 30 0 0 22 0 50 C 0 78 30 100 70 100 C 44 86 36 70 36 50 C 36 30 44 14 70 0 Z",
    "cross": "M 34 0 L 66 0 L 66 34 L 100 34 L 100 66 L 66 66 L 66 100 L 34 100 L 34 66 L 0 66 L 0 34 L 34 34 Z",
    "lightning": "M 58 0 L 8 58 L 44 58 L 30 100 L 92 38 L 56 38 L 80 0 Z",
    "arrow": "M 0 32 L 56 32 L 56 0 L 100 50 L 56 100 L 56 68 L 0 68 Z",
    "gear": gear(),
    "shield": "M 50 0 C 66 10 84 14 100 14 C 100 60 84 86 50 100 C 16 86 0 60 0 14 C 16 14 34 10 50 0 Z",
    "wave": "M 0 100 L 0 40 C 14 0 30 0 40 34 C 50 66 62 66 72 34 C 80 4 92 4 100 30 L 100 100 Z"}
LINES = {  # Drawn as a thick line.
    "ring": CIRCLE, "arc": "M 0 100 C 0 -34 100 -34 100 100", "hook": "M 60 0 L 60 62 C 60 112 0 112 0 66 L 14 78", "squiggle": "M 0 50 C 12 -16 24 -16 34 50 C 44 116 56 116 66 50 C 76 -16 88 -16 100 50", "smile": "M 0 0 C 20 110 80 110 100 0"}
SHAPES = ["box", "round_box", "pill", *PATHS, *LINES, "stick"]
NUMBER = re.compile(r"-?\d+(?:\.\d+)?")


def darker(color, share=0.24, into=INK):
    a, b = ([int(c[i:i + 2], 16) for i in (1, 3, 5)] for c in (color, into))
    return "#" + "".join(f"{round(x + (y - x) * share):02X}" for x, y in zip(a, b))


def color_of(name):
    return name if name.startswith("#") else COLORS.get(name, COLORS["silver"])


def stretched(path, left, top, width, height):
    """A path of the grid, put into this rectangle. Only absolute commands with pairs of numbers."""
    numbers, turn = [], [0]

    def put(match):
        turn[0] += 1
        value = float(match[0]) / 100
        return f"{round(left + value * width, 1):g}" if turn[0] % 2 else f"{round(top + value * height, 1):g}"

    return NUMBER.sub(put, path)


def box_path(left, top, width, height, radius):
    r, k = min(radius, width / 2, height / 2), 0.45
    x, y, right, bottom = left, top, left + width, top + height
    f = lambda *values: " ".join(f"{round(v, 1):g}" for v in values)
    return (f"M {f(x + r, y)} L {f(right - r, y)} C {f(right - r * k, y, right, y + r * k, right, y + r)} L {f(right, bottom - r)} C {f(right, bottom - r * k, right - r * k, bottom, right - r, bottom)} "
            f"L {f(x + r, bottom)} C {f(x + r * k, bottom, x, bottom - r * k, x, bottom - r)} L {f(x, y + r)} C {f(x, y + r * k, x + r * k, y, x + r, y)} Z")


def outline(shape, left, top, width, height):
    if shape in ("box", "round_box", "pill", "stick"):
        small = min(abs(width), abs(height))
        return box_path(left, top, width, height, {"box": min(4, small * 0.1), "round_box": small * 0.24}.get(shape, small / 2))
    return stretched(PATHS[shape], left, top, width, height)


def draw(part, scale, middle=(50, 50), ink=6.0, tint=lambda color: color):
    """The engine's shapes for one part of a drawing, without id and parent. `middle` is the point of the grid that becomes 0, 0."""
    shape = part["shape"]
    if shape == "picture":  # A person's own, from the asset library. `of` is its height on a stage at scale 1.
        size = round(part["h"] * scale / part["of"], 4)
        return [{"type": "sprite", "asset": part["asset"], "transform": {"position": [round((part["x"] - middle[0]) * scale, 1), round((part["y"] - middle[1]) * scale, 1)], "scale": [size, size]}}]
    width, height = max(part["w"] * scale, 3), max(part["h"] * scale, 3)
    place = {"position": [round((part["x"] - middle[0]) * scale, 1), round((part["y"] - middle[1]) * scale, 1)], **({"rotation": part["turn"]} if part.get("turn") else {})}
    color, thick = tint(color_of(part.get("color", "silver"))), max(ink * 1.6, part.get("thick", 6) * scale)
    base = {"type": "shape", "shape": "path", "transform": place}
    if shape in LINES:
        path = stretched(LINES[shape], -width / 2, -height / 2, width, height)
        clear = {"fill": "#00000000"}
        if color.upper() == INK or part.get("color") == "black":
            return [{**base, "path": path, **clear, "stroke": INK, "stroke_width": round(thick, 1)}]
        return [{**base, "path": path, **clear, "stroke": INK, "stroke_width": round(thick + ink * 1.7, 1)}, {**base, "path": path, **clear, "stroke": color, "stroke_width": round(thick, 1)}]
    small = min(width, height)
    line = min(ink, max(2.0, small * 0.16))
    path, edge = outline(shape, -width / 2, -height / 2, width, height), min(small * 0.15, 15)
    ends = {"stroke": INK, "stroke_width": round(line, 1)}
    if part.get("flat") or edge < 3.5 or shape in ("lightning", "star", "spiky", "gear", "moon", "arrow", "ragged"):  # Their corners would stick out of the shaded edge.
        return [{**base, "path": path, "fill": color, **ends}]
    # The light comes from the upper left, however the part is turned, so the darker edge is on the other side.
    turn = math.radians(part.get("turn", 0))
    x, y = -math.cos(turn) - math.sin(turn), math.sin(turn) - math.cos(turn)
    left, top = (edge * max(0, min(1, 0.5 + each / 2)) for each in (x, y))
    lit = outline(shape, -width / 2 + left, -height / 2 + top, width - edge, height - edge)
    return [{**base, "path": path, "fill": darker(color)}, {**base, "path": lit, "fill": color}, {**base, "path": path, "fill": "#00000000", **ends}]


def parts_of(text):
    """Parts in short form, one per line: shape x y w h color [turn] [thick=n] [flat]."""
    out = []
    for row in re.split(r"[;\n]+", text):
        words = row.split()
        if not words:
            continue
        part = {"shape": words[0], **dict(zip("xywh", map(float, words[1:5]))), "color": words[5]}
        for word in words[6:]:
            if word == "flat":
                part["flat"] = True
            elif word.startswith("thick="):
                part["thick"] = float(word[6:])
            else:
                part["turn"] = float(word)
        out.append(part)
    return out


def extent(part):
    """The rectangle around a part, on the grid: left, top, right, bottom."""
    turn = math.radians(part.get("turn", 0))
    wide = (abs(part["w"] * math.cos(turn)) + abs(part["h"] * math.sin(turn))) / 2
    high = (abs(part["w"] * math.sin(turn)) + abs(part["h"] * math.cos(turn))) / 2
    return part["x"] - wide, part["y"] - high, part["x"] + wide, part["y"] + high


def around(parts):
    boxes = [extent(part) for part in parts]
    return min(b[0] for b in boxes), min(b[1] for b in boxes), max(b[2] for b in boxes), max(b[3] for b in boxes)

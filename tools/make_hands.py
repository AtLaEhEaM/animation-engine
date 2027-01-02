"""Draws the hands of Balthazar's rig and writes them into templates/characters/balthazar.json.

Usage: python tools/make_hands.py [preview.png]
A hand hangs down from its wrist at (0, 0), and its thumb points to x > 0. Each is the outline of round strokes
(fingers, thumb, palm) melted together, and the lines between its fingers. The engine picks and mirrors them.
Needs: pip install shapely (and pillow for the preview)
"""
import json, math, re, sys
from pathlib import Path

from shapely.affinity import scale
from shapely.geometry import LineString, Point
from shapely.ops import unary_union

SIZE = 1.2
RIG = Path(__file__).resolve().parent.parent / "templates/characters/balthazar.json"


def stroke(width, *points, tip=None):
    """A round stroke through the points, that gets thinner or thicker towards `tip`."""
    line, steps = LineString(points), 14
    return unary_union([Point(line.interpolate(i / steps, normalized=True)).buffer((width + ((tip or width) - width) * i / steps) / 2, 24) for i in range(steps + 1)]
                       + [LineString([line.interpolate(i / steps, normalized=True), line.interpolate((i + 1) / steps, normalized=True)]).buffer(min(width, tip or width) / 2, 24) for i in range(steps)])


def finger(x, y, angle, length, width=14.5, curl=0.0):
    """From its knuckle, `angle` degrees from straight down towards the thumb. `curl` bends its end."""
    bent = math.radians(angle + curl)
    angle = math.radians(angle)
    middle = (x + math.sin(angle) * length * 0.55, y + math.cos(angle) * length * 0.55)
    return stroke(width, (x, y), middle, (middle[0] + math.sin(bent) * length * 0.45, middle[1] + math.cos(bent) * length * 0.45), tip=width - 1.5)


WRIST = stroke(25, (0, -12), (0, 10), tip=29)
HANDS = {
    # Hangs at ease: the fingers together and a little bent.
    "relaxed": ([WRIST, stroke(33, (0, 12), (1, 24)), finger(-9, 28, -2, 27, curl=18), finger(-1, 30, 3, 30, curl=18), finger(8, 27, 7, 27, curl=18), finger(9, 12, 42, 28, 13, -34)],
                [[(-5, 41), (-3, 52)], [(4, 41), (7, 52)]]),
    # All fingers spread: waving, explaining, grabbing his head.
    "open": ([WRIST, stroke(36, (-1, 13), (0, 24)), finger(-11, 27, -24, 31, 14), finger(-1, 31, -3, 36, 14.5), finger(9, 28, 17, 33, 14), finger(10, 13, 62, 31, 14, -12)],
             [[(-10, 15), (-3, 18), (5, 17)]]),
    "fist": ([WRIST, stroke(40, (-1, 18), (1, 24)), stroke(17, (-13, 33), (12, 34)), finger(15, 20, 12, 15, 14, -60)],
             [[(-8, 31), (-8, 41)], [(1, 32), (1, 42)], [(17, 30), (9, 29), (6, 24)]]),
    # One finger out, the others folded.
    "point": ([WRIST, stroke(36, (-1, 16), (-1, 23)), stroke(17, (-12, 31), (2, 32)), finger(8, 24, 2, 46, 14), finger(12, 13, 52, 21, 13, 20)],
              [[(-8, 30), (-8, 39)], [(1, 31), (1, 41)]]),
}


def path_of(shape):
    """Curves through the middles of the edges of a simplified outline, which makes it smooth."""
    ring = [*shape.simplify(0.35).exterior.coords][:-1]
    rounded = lambda value: f"{round(value, 1):g}"
    at = lambda p: f"{rounded(p[0])} {rounded(p[1])}"
    middle = lambda a, b: ((a[0] + b[0]) / 2, (a[1] + b[1]) / 2)
    return f"M {at(middle(ring[-1], ring[0]))} " + " ".join(f"Q {at(p)} {at(middle(p, after))}" for p, after in zip(ring, ring[1:] + ring[:1])) + " Z"


def hands():
    out = {}
    for name, (parts, lines) in HANDS.items():
        melted = unary_union(parts)
        melted = melted.buffer(3.2, 16).buffer(-3.2, 16).buffer(-2, 16).buffer(2, 16)  # Soft where two fingers meet.
        out[name] = {"path": path_of(scale(melted, SIZE, SIZE, origin=(0, 0))), "lines": " ".join("M " + " L ".join(f"{x * SIZE:g} {y * SIZE:g}" for x, y in line) for line in lines)}
    return out


def main():
    made = hands()
    text = RIG.read_text(encoding="utf-8")
    block = '"hands": {\n' + ",\n".join(f"    {json.dumps(name)}: {json.dumps(hand)}" for name, hand in made.items()) + "\n  }"
    text = re.sub(r'"hands": \{\n.*?\n  \}', lambda _: block, text, flags=re.S) if '"hands": {' in text else text.replace('  "parts": [', f"  {block},\n" + '  "parts": [', 1)
    RIG.write_text(text, encoding="utf-8", newline="\n")
    if len(sys.argv) > 1:
        from PIL import Image, ImageDraw
        picture = Image.new("RGB", (1200, 420), "#5BA7C9")
        draw = ImageDraw.Draw(picture)
        for i, (parts, lines) in enumerate(HANDS.values()):
            place = lambda p: (150 + 300 * i + p[0] * 4, 90 + p[1] * 4)
            ring = [place(p) for p in unary_union(parts).buffer(3.2).buffer(-5.2).buffer(2).exterior.coords]
            draw.polygon(ring, fill="#F0C09A")
            draw.line(ring, fill="#17131C", width=18, joint="curve")
            for line in lines:
                draw.line([place(p) for p in line], fill="#17131C", width=12, joint="curve")
        picture.save(sys.argv[1])


if __name__ == "__main__":
    main()

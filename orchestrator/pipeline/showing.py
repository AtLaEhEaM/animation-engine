"""A picture with one clear thing in it: large, in the middle, on a plain colourful background. Code places everything.

It is a scene whose props have a `layout`:
one   one thing that fills the picture, with its name under it
two   two things that are compared, or of which one goes to the other
many  exactly so many of a thing, up to 12, in rows. More become a heap with the number over it
The things move, grow and break like those of any scene.
"""
import math

from ..pictures.shapes import INK
from .scenery import Scenery, Thing

HOMES = {"road": {"car", "sports_car", "truck", "bus", "motorbike", "bicycle", "tractor"}, "ocean": {"boat", "ship", "shark", "fish", "whale", "iceberg"}, "space": {"rocket", "planet", "satellite", "black_hole", "moon"}}  # What is seen where it belongs.
ROWS = 12  # So many of a thing can still be counted.


def home(names):
    """The place where all these things belong, or None for the plain background."""
    return next((place for place, all_of_it in HOMES.items() if names and set(names) <= all_of_it), None)


class Showing(Scenery):
    CLOSEST = 1.12, 1.4  # Nearer, the name of the thing would lie under the captions.
    fades = False  # After an explosion the picture would be empty.

    def __init__(self, *given):
        super().__init__(*given)
        self.layout, self.count_of = self.props["layout"], self.props.get("count", 1)
        self.middle_x, self.middle_y = (self.w / 2, 740) if self.tall else (self.w / 2, 420)
        self.LABEL = 118 if self.tall else 84
        self.room = (900, 740) if self.tall else (1300, 520)

    def background(self):
        if self.place != "stage":
            super().background()
            return
        # A bright disc lifts the thing off the pattern.
        name, size = self.name("disc"), min(self.w, self.h) * 0.94
        self.add(name, type="shape", shape="ellipse", size=[round(size), round(size)], fill="#FFFFFF3D", stages=[self.stage], layer="background", z=5, transform={"position": [round(self.middle_x), round(self.middle_y)]})
        self.loop(name, "scale", [[1, 1], [1.05, 1.05]], 900)

    def arrange(self):
        self.held, self.mounts, self.grid = {}, {}, []
        things = list(self.things.values())
        self.labelled = {thing.id for thing in things if thing.given.get("label")}
        for number, thing in enumerate(things[:2]):
            thing.level, room = "air", self.room
            x, y = self.middle_x, self.middle_y
            if self.layout == "two":
                room = (self.room[0], 300 if number else 360) if self.tall else (640, 460)  # The lower one leaves room for the name above it.
                x, y = (x, y + (-225 if not number else 300)) if self.tall else (x + (-420 if not number else 420), y)
            elif self.layout == "many" and self.count_of <= ROWS:
                room = self.rows(thing)
                x, y = self.grid[0]
            elif self.layout == "many":
                thing.level, room, y = "ground", (self.w * (0.3 if self.tall else 0.16), self.h * 0.17), self.middle_y + self.room[1] / 2
            elif self.place != "stage":
                thing.level, y = "ground", self.ground + 40
            thing.high = 1e9
            thing.fit(*room)
            thing.at = thing.now = (round(x), round(y))
            thing.z = 30 + number

    def do_appear(self, thing, params, begin):
        """What the picture is about is there when it is cut to, and only jumps. An empty picture tells nothing."""
        if thing.id != "thing":
            return super().do_appear(thing, params, begin)
        self.show(thing, 0)
        self.clip(self.name(thing.id), "scale", begin, 320, keys=[(0, [0.86, 0.86], "ease_out"), (0.6, [1.08, 1.08], "ease_in_out"), (1, [1, 1], "linear")])

    def rows(self, thing):
        """Rows and columns in which so many things get as large as possible. Returns the room of one."""
        left, top, right, bottom = thing.box
        width, height = self.room
        def fits(columns):
            rows = math.ceil(self.count_of / columns)
            return min(width / columns / (right - left), height / rows / (bottom - top))
        columns = max(range(1, self.count_of + 1), key=lambda columns: (round(fits(columns), 3), self.count_of % columns == 0))
        rows, wide = math.ceil(self.count_of / columns), min(width / columns, (right - left) * fits(columns) * 1.12)
        high = min(height / rows, (bottom - top) * fits(columns) * 1.08)
        for i in range(self.count_of):
            row, here = i // columns, min(columns, self.count_of - i // columns * columns)
            self.grid.append((self.middle_x + (i % columns - (here - 1) / 2) * wide, self.middle_y + (row - (rows - 1) / 2) * high))
        return wide * 0.86, high * 0.88

    def label(self, thing, text, own=None, color=None):
        """The name of a thing. Under rows of them it stands in the middle."""
        if not self.grid:
            return super().label(thing, text, own, color)
        name = self.name(own or thing.id + "_label")
        size = min(self.LABEL, self.w * 0.8 / self.c.width_of(text)) * self.c.scales.get(name, 1.0)
        if size:
            y = max(y for _, y in self.grid) + thing.high / 2 + size * 0.8
            self.add(name, type="text", text=text, style="title", size=round(size), stages=[self.stage], layer="foreground", z=4, color="#FFFFFF", stroke=INK, stroke_width=round(size * 0.24), transform={"position": [round(self.middle_x), round(y)]})
            self.element("words", name, thing.id, self.c.width_of(text) * size, size)
        return name

    def do_pile_up(self, thing, params, begin):
        if not self.grid:
            return super().do_pile_up(thing, params, begin)
        self.do_appear(thing, params, begin)
        landed = [begin]
        for i, (x, y) in enumerate(self.grid[1:], 1):
            name = self.put(thing, f"{thing.id}_c{i}", at=(round(x), round(y)))
            thing.copies = i
            at = begin + i * min(150, 1200 / len(self.grid))
            self.c.clip(f"{name}_hide", type="set", target=name, property="opacity", start_ms=0, value=0)
            self.clip(name, "opacity", max(at, 1), value=1)
            self.clip(name, "scale", at, 260, keys=[(0, [0.4, 0.4], "ease_out"), (0.65, [1.14, 1.14], "ease_in_out"), (1, [1, 1], "linear")])
            landed.append(at)
        return landed

    def size(self, thing, begin, factor):
        super().size(thing, begin, 1.08 if factor > 1 else factor)

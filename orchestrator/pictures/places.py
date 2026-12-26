"""What lies behind a scene: a sky or a wall, something far away, and a ground, in layers that move a little.

A place is a list of layers. Each has shapes in the world's coordinates and a movement: how far it goes to the side and
back or on, and how long that takes. Its colours lean towards the colours of the video, so that all pictures belong together.
"""
import random

from .shapes import INK, darker, outline, stretched, PATHS

OVER = 100  # Places are painted a little beyond the picture, because the camera moves.
SKIES = {"day": ("#8CCBEA", "#B9E2F0", "#DDF1EE"), "sunset": ("#E8795A", "#F3A565", "#FAD28B"), "night": ("#16204D", "#24336E", "#3A4B8C"), "storm": ("#3B4458", "#56617A", "#7B879C")}
OUTDOORS = {"ocean": "the open sea, seen from the side, with waves in front", "beach": "sand, the sea and a palm tree", "desert": "dunes and cactuses", "mountains": "high snowy mountains and grass", "forest": "many trees",
            "farm": "a field with a fence and a barn", "city": "tall houses with windows and a street", "road": "a long road through hills", "graveyard": "gravestones and bare trees", "sky": "high up between clouds, no ground"}
INDOORS = {"underwater": "deep under the sea, with bubbles and seaweed", "space": "stars and planets, on the ground of the moon", "dungeon": "a dark stone cellar with bars and torches", "factory": "a hall with pipes and big wheels", "warehouse": "a hall with high shelves full of boxes",
           "office": "desks, a window and a clock", "kitchen": "tiles, a stove and shelves", "bank": "a vault with a huge round steel door and gold", "laboratory": "shelves with coloured bottles", "court": "columns and a judge's bench", "stage": "a theatre with red curtains and a spotlight", "bedroom": "a window at night, a lamp and a carpet"}
PLACES = {**OUTDOORS, **INDOORS}


class Painter:
    def __init__(self, width, height, ground, time, look, seed):
        self.w, self.h, self.g, self.time = width, height, ground, time
        self.left, self.top, self.right, self.bottom = -OVER, -OVER, width + OVER, height + OVER
        self.chance, self.look = random.Random(seed), look
        self.layers = []

    def tint(self, color, share=0.14):
        """A little of the video's own colour, and dark at night."""
        if self.look.get("pattern_2"):
            color = darker(color, share, self.look["pattern_2"])
        return darker(color, 0.45, "#16204D") if self.time == "night" else darker(color, 0.25, "#3B4458") if self.time == "storm" else color

    def layer(self, sway=0, period=6000, rise=0, on=0):
        """Shapes added from now on move together: `sway` to the side and back, `rise` up and down, `on` straight on."""
        self.layers.append({"shapes": [], "sway": sway, "period": period, "rise": rise, "on": on})
        return self

    def path(self, path, color, line=5, plain=False):
        shape = {"type": "shape", "shape": "path", "path": path, "fill": color if plain else self.tint(color), "transform": {"position": [0, 0]}}
        if line:
            shape.update(stroke=INK, stroke_width=line)
        self.layers[-1]["shapes"].append(shape)

    def box(self, x, y, w, h, color, line=5, radius=0, plain=False):
        """From its upper left corner."""
        from .shapes import box_path
        self.path(box_path(x, y, w, h, radius), color, line, plain)

    def boxes(self, places, color, line=0, plain=False):
        """Many boxes of one colour as one shape."""
        self.path(" ".join(f"M {x:.0f} {y:.0f} L {x + w:.0f} {y:.0f} L {x + w:.0f} {y + h:.0f} L {x:.0f} {y + h:.0f} Z" for x, y, w, h in places), color, line, plain)

    def shape(self, name, x, y, w, h, color, line=5, plain=False):
        """One of the simple shapes, by its middle."""
        self.path(outline(name, x - w / 2, y - h / 2, w, h) if name in PATHS or name in ("box", "round_box", "pill") else name, color, line, plain)

    def shapes(self, name, places, color, line=5, plain=False):
        self.path(" ".join(stretched(PATHS[name], x - w / 2, y - h / 2, w, h) for x, y, w, h in places), color, line, plain)

    def hills(self, y, height, count, color, line=5, sharp=False):
        """Rolling hills, or mountains if sharp, from side to side and down to the edge."""
        wide = (self.right - self.left + 300) / count
        out, x = f"M {self.left - 150} {self.bottom} L {self.left - 150} {y}", self.left - 150
        for _ in range(count):
            up = height * (0.6 + 0.4 * self.chance.random())
            out += f" L {x + wide / 2:.0f} {y - up:.0f} L {x + wide:.0f} {y}" if sharp else f" C {x + wide * 0.3:.0f} {y - up:.0f} {x + wide * 0.7:.0f} {y - up:.0f} {x + wide:.0f} {y}"
            x += wide
        self.path(out + f" L {x:.0f} {self.bottom} Z", color, line)

    def water(self, y, high, length, color, line=5):
        """Waves as wide as `length`, with a margin for their movement."""
        x = self.left - 2 * length
        out = f"M {x} {self.bottom} L {x} {y}"
        while x < self.right + 2 * length:
            out += f" Q {x + length / 2:.0f} {y + high * 2:.0f} {x + length:.0f} {y}"
            x += length
        self.path(out + f" L {x} {self.bottom} Z", color, line)

    def sky(self):
        colors = SKIES[self.time]
        tall = self.g - self.top + 40
        self.layer()
        for i, color in enumerate(colors):
            y = self.top + tall * i / 3
            if i == 0:
                self.boxes([(self.left, self.top, self.right - self.left, self.bottom - self.top)], darker(color, 0.12, self.look.get("pattern_2", color)), plain=True)
            else:
                self.path(f"M {self.left} {self.bottom} L {self.left} {y:.0f} Q {self.w * 0.25:.0f} {y - 60:.0f} {self.w / 2:.0f} {y:.0f} Q {self.w * 0.75:.0f} {y + 60:.0f} {self.right} {y:.0f} L {self.right} {self.bottom} Z", darker(color, 0.12, self.look.get("pattern_2", color)), 0, plain=True)
        x, y = self.w * 0.84, self.h * 0.17
        if self.time == "night":
            self.layer(rise=4, period=5000)
            self.shapes("star", [(self.chance.uniform(0, self.w), self.chance.uniform(20, self.g * 0.6), s, s) for s in [12, 16, 22] * 9], "#FFF3C4", 0, plain=True)
            self.shape("moon", x, y, 110, 160, "#FBE9A9", 5, plain=True)
        elif self.time != "storm":
            self.layer(rise=8, period=7000)
            self.shape("circle", x, y, 170, 170, "#FFDF6B" if self.time == "day" else "#FFC04A", 5, plain=True)
        if self.time != "night":
            self.clouds(3 if self.time != "storm" else 7, "#FFFFFF" if self.time != "storm" else "#5A6478")

    def clouds(self, count, color):
        self.layer(on=120)
        for i in range(count):
            wide = self.chance.uniform(220, 380)
            self.shape("cloud", self.w * (i + 0.3 + 0.3 * self.chance.random()) / count - 80, self.h * self.chance.uniform(0.1, 0.32), wide, wide * 0.42, color, 5, plain=True)

    def room(self, wall, floor, stripe=None):
        self.layer()
        self.boxes([(self.left, self.top, self.right - self.left, self.bottom - self.top)], wall)
        if stripe:
            step = 160
            self.boxes([(x, self.top, step // 2, self.g - self.top) for x in range(self.left, self.right, step)], stripe)
        self.box(self.left - 20, self.g - 40, self.right - self.left + 40, self.bottom - self.g + 80, floor)
        self.box(self.left - 20, self.g - 62, self.right - self.left + 40, 24, darker(floor, 0.3))

    # ---- The places ----

    def paint(self, place):
        if place in OUTDOORS:
            self.sky()
        getattr(self, "paint_" + place)()
        return self.layers

    def paint_ocean(self):
        self.layer(sway=30, period=9000).water(self.g - 190, 18, 170, "#3F87B8")
        self.layer(sway=-50, period=7000, rise=6).water(self.g - 110, 24, 210, "#2F74A8")

    def front_ocean(self):
        """In front of everybody, so that boats and fish are in the water."""
        self.layer(sway=70, period=5000, rise=9).water(self.g - 10, 30, 240, "#25608F")
        self.layer(sway=-90, period=4300, rise=12).water(self.g + 70, 34, 280, "#1D4E78")

    def paint_beach(self):
        self.layer(sway=40, period=7000).water(self.g - 200, 18, 180, "#3F9FC0")
        self.layer().hills(self.g - 70, 60, 2, "#EBCB8B")
        x = self.w * 0.93
        self.path(f"M {x - 14} {self.g + 20} Q {x - 50} {self.g - 250} {x - 20} {self.g - 470} L {x + 6} {self.g - 470} Q {x - 20} {self.g - 250} {x + 26} {self.g + 20} Z", "#96603A")
        self.layer(sway=8, period=3000)
        for dx, dy, w, h in ((-110, -10, 210, 60), (90, -10, 210, 60), (-70, -70, 180, 56), (60, -76, 180, 56)):
            self.shape("leaf", x - 8 + dx, self.g - 470 + dy, w, h, "#4F9E5A")

    def paint_desert(self):
        self.layer(sway=10, period=12000).hills(self.g - 120, 130, 3, "#E2A867")
        self.layer().hills(self.g - 30, 80, 2, "#EFC07C")
        for x, s in ((self.w * 0.08, 1), (self.w * 0.9, 1.3)):
            y = self.g - 30
            self.box(x - 90 * s, y - 170 * s, 34 * s, 90 * s, "#4F8F5B", radius=17 * s)
            self.box(x - 80 * s, y - 100 * s, 80 * s, 30 * s, "#4F8F5B", radius=14 * s)
            self.box(x - 28 * s, y - 260 * s, 56 * s, 280 * s, "#5BA368", radius=28 * s)

    def paint_mountains(self):
        self.layer(sway=8, period=14000).hills(self.g - 130, 520, 4, "#8596B8", sharp=True)
        self.layer().hills(self.g - 80, 120, 4, "#6FA76B")
        self.layer().hills(self.g - 20, 50, 2, "#84BF72")

    def paint_forest(self):
        self.layer(sway=6, period=9000)
        self.trees(self.g - 70, 9, 420, "#3F7F5C")
        self.layer().hills(self.g - 60, 50, 3, "#5E9E5C")
        self.layer(sway=5, period=5000)
        for x in (self.w * 0.03, self.w * 0.97):
            self.tree(x, self.g, 560, "#4F9A63")
        self.layer().hills(self.g + 10, 30, 2, "#78B567")

    def tree(self, x, y, size, color):
        self.box(x - size * 0.05, y - size * 0.4, size * 0.1, size * 0.42, "#7A4E30")
        for up, wide in ((0.32, 0.56), (0.52, 0.46), (0.72, 0.34)):
            self.shape("triangle", x, y - size * (up + 0.12), size * wide, size * 0.4, color)

    def trees(self, y, count, size, color):
        self.shapes("triangle", [(self.w * (i + 0.5) / count, y - size * s / 2, size * 0.5 * s, size * s) for i, s in ((i, self.chance.uniform(0.7, 1.05)) for i in range(count))], color)

    def paint_farm(self):
        self.layer(sway=8, period=12000).hills(self.g - 140, 130, 3, "#8DBE6A")
        x, y = self.w * 0.9, self.g - 130
        self.path(f"M {x - 130} {y} L {x - 130} {y - 150} L {x - 80} {y - 230} L {x} {y - 270} L {x + 80} {y - 230} L {x + 130} {y - 150} L {x + 130} {y} Z", "#C8453B")
        self.box(x - 45, y - 110, 90, 110, "#F7EBCF")
        self.layer().hills(self.g - 60, 40, 2, "#A9CF74")
        self.boxes([(x, self.g - 150, 24, 130) for x in range(self.left, self.right, 150)] + [(self.left, self.g - 122, self.right - self.left, 20), (self.left, self.g - 76, self.right - self.left, 20)], "#F2E2BF", 4)
        self.box(self.left - 20, self.g - 26, self.right + 140, self.bottom, "#7DB35C")

    def paint_city(self):
        lights = "#FFE08A" if self.time in ("night", "sunset") else "#DCEFF5"
        for y, tall, count, color, sway in ((self.g - 60, 620, 9, "#7C8FB8", 6), (self.g - 40, 420, 7, "#A4748F", 0)):
            self.layer(sway=sway, period=14000)
            wide, places, windows = (self.right - self.left) / count, [], []
            for i in range(count):
                high = tall * self.chance.uniform(0.55, 1)
                x = self.left + i * wide
                places.append((x + 6, y - high, wide - 12, high + 60))
                windows += [(x + wide * c, y - high + 36 + r * 74, wide * 0.16, 40) for c in (0.16, 0.42, 0.68) for r in range(int((high - 40) // 74)) if self.chance.random() < 0.8]
            self.boxes(places, color, 5)
            self.boxes(windows, lights, 3, plain=True)
        self.layer().box(self.left - 20, self.g - 40, self.right + 140, self.bottom, "#596070")
        self.box(self.left - 20, self.g - 60, self.right + 140, 30, "#B9BEC8")
        self.boxes([(x, self.g + 120, 120, 14) for x in range(self.left, self.right, 240)], "#F7EBCF")

    def paint_road(self):
        self.layer(sway=10, period=12000).hills(self.g - 160, 180, 3, "#7FB08A")
        self.layer().hills(self.g - 90, 70, 3, "#93C47D")
        self.box(self.left - 20, self.g - 80, self.right + 140, self.bottom, "#5A6070")
        self.layer(on=-500)
        self.boxes([(x, self.g + 26, 150, 18) for x in range(self.left, self.right + 9000, 300)], "#FBF0C9")

    def paint_graveyard(self):
        self.layer(sway=6, period=12000).hills(self.g - 130, 110, 3, "#56707A")
        for x in (0.1, 0.36, 0.62, 0.9):
            self.shape("arch", self.w * x, self.g - 150, 120, 190, "#9AA5B4")
            self.shape("cross", self.w * x, self.g - 180, 44, 60, "#6C7788", 3)
        self.layer().hills(self.g - 60, 40, 3, "#5E8263")

    def paint_sky(self):
        self.clouds(4, "#FFFFFF")
        self.layer(sway=40, period=9000)
        for i in range(5):
            self.shape("cloud", self.w * i / 4, self.g + 100, self.w * 0.34, 330, "#FFFFFF", 5, plain=True)

    def paint_underwater(self):
        self.layer()
        for i, color in enumerate(("#4FB0C6", "#3A93B5", "#2A759E", "#1E5A85")):
            y = self.top + (self.bottom - self.top) * i / 4
            self.path(f"M {self.left} {self.bottom} L {self.left} {y:.0f} Q {self.w / 2:.0f} {y + (50 if i else 0):.0f} {self.right} {y:.0f} L {self.right} {self.bottom} Z", color, 0)
        self.layer(sway=30, period=8000)
        self.path(" ".join(f"M {self.w * x:.0f} {self.top} L {self.w * (x + 0.07):.0f} {self.top} L {self.w * (x - 0.02):.0f} {self.g} L {self.w * (x - 0.2):.0f} {self.g} Z" for x in (0.3, 0.55, 0.85)), "#FFFFFF1C", 0, plain=True)
        self.layer().hills(self.g - 30, 60, 3, "#D9BF86")
        self.layer(sway=22, period=2600)
        for x in (0.04, 0.09, 0.93, 0.98):
            self.path(f"M {self.w * x - 16:.0f} {self.g + 30} Q {self.w * x - 60:.0f} {self.g - 130} {self.w * x:.0f} {self.g - 260} Q {self.w * x + 40:.0f} {self.g - 130} {self.w * x + 20:.0f} {self.g + 30} Z", "#3E9E6B")
        self.layer(rise=-60, period=3600)
        self.shapes("circle", [(self.chance.uniform(0, self.w), self.chance.uniform(60, self.g), s, s) for s in [16, 24, 34] * 5], "#FFFFFF55", 3, plain=True)

    def paint_space(self):
        self.layer()
        self.boxes([(self.left, self.top, self.right - self.left, self.bottom - self.top)], darker("#14133A", 0.3, self.look.get("background", "#14133A")), plain=True)
        self.layer(sway=14, period=9000)
        self.shapes("star", [(self.chance.uniform(0, self.w), self.chance.uniform(10, self.g * 0.85), s, s) for s in [10, 14, 20, 28] * 11], "#FFF3C4", 0, plain=True)
        self.layer(rise=12, period=8000)
        self.shape("circle", self.w * 0.86, self.h * 0.2, 210, 210, "#C86A7E", plain=True)
        self.box(self.w * 0.86 - 190, self.h * 0.2 - 14, 380, 26, "#F0C36B", radius=13, plain=True)
        self.shape("circle", self.w * 0.1, self.h * 0.16, 110, 110, "#6FB7C9", plain=True)
        self.layer().hills(self.g - 40, 60, 3, "#A9A6C4")
        self.shapes("circle", [(self.w * x, self.g + y, w, w * 0.28) for x, y, w in ((0.15, 60, 170), (0.45, 130, 230), (0.72, 40, 130), (0.93, 120, 190))], "#8783A8", 4)

    def bricks(self, color):
        out = []
        for row, y in enumerate(range(self.top, int(self.g) - 60, 90)):
            out += [(x + (row % 2) * 90, y, 170, 80) for x in range(self.left - 90, self.right, 180) if self.chance.random() < 0.45]
        self.boxes(out, color)

    def paint_dungeon(self):
        self.room("#4C4F66", "#6B6478")
        self.bricks("#5A5E78")
        x, y = self.w * 0.5, self.h * 0.26
        self.shape("arch", x, y, 220, 230, "#1F2440")
        self.boxes([(x - 80 + i * 40, y - 100, 12, 214) for i in range(5)], "#8B93A8", 4)
        self.layer(sway=4, period=500)
        for each in (0.2, 0.8):
            self.box(self.w * each - 11, self.h * 0.36, 22, 110, "#7A4E30")
            self.shape("flame", self.w * each, self.h * 0.31, 74, 110, "#F08A3C", plain=True)
            self.shape("flame", self.w * each, self.h * 0.33, 38, 62, "#FFD95E", 0, plain=True)

    def paint_factory(self):
        self.room("#8FA6AE", "#6E6A78", "#879EA7")
        self.box(self.left, self.h * 0.08, self.right + 100, 46, "#5F9B7A")
        self.boxes([(self.w * x, self.h * 0.06, 26, 78) for x in (0.12, 0.45, 0.78)], "#4A7C61", 5)
        self.box(self.w * 0.2, self.h * 0.12, 46, self.g - self.h * 0.12 - 60, "#C98F56")
        self.layer(rise=5, period=1500)
        for x, y, s in ((0.62, 0.32, 300), (0.76, 0.46, 200), (0.06, 0.45, 240)):
            self.shape("gear", self.w * x, self.h * y, s, s, "#7E8FA0")
            self.shape("circle", self.w * x, self.h * y, s * 0.36, s * 0.36, "#5D6B7B")

    def paint_warehouse(self):
        self.room("#C7B08E", "#8E8378")
        for top in (0.12, 0.36, 0.6):
            y = self.h * top
            self.boxes([(x + self.chance.uniform(0, 30), y + 170 - s, s, s) for x, s in ((x, self.chance.uniform(80, 150)) for x in range(self.left, self.right, 190)) if self.chance.random() < 0.85], "#C08C57", 5)
            self.box(self.left - 20, y + 170, self.right + 140, 24, "#5B6E8C")
        self.boxes([(self.w * x, self.top, 26, self.g - self.top - 60) for x in (0.02, 0.34, 0.66, 0.98)], "#4B5C78", 5)

    def window(self, x, y, w, h, inside="#BFE3EF"):
        self.box(x, y, w, h, "#FBF7EA", 6)
        self.boxes([(x + 14, y + 14, w / 2 - 21, h - 28), (x + w / 2 + 7, y + 14, w / 2 - 21, h - 28)], inside, 4)

    def paint_office(self):
        self.room("#A9C3C9", "#9A7B6A", "#A2BCC3")
        self.window(self.w * 0.36, self.h * 0.1, self.w * 0.28, self.h * 0.3)
        self.box(self.w * 0.06, self.h * 0.14, self.w * 0.18, 150, "#D9AE77")
        self.boxes([(self.w * 0.075 + i * 70, self.h * 0.16 + (i % 2) * 40, 52, 52) for i in range(4)], "#FFE58A", 3)
        self.shape("circle", self.w * 0.84, self.h * 0.2, 130, 130, "#FBF7EA")
        self.boxes([(self.w * 0.84 - 4, self.h * 0.2 - 46, 8, 48), (self.w * 0.84, self.h * 0.2 - 4, 36, 8)], INK, plain=True)

    def paint_kitchen(self):
        self.room("#F0D9B5", "#B06B53")
        self.boxes([(x, y, 84, 84) for r, y in enumerate(range(int(self.h * 0.42), int(self.g) - 70, 94)) for x in range(self.left + (r % 2) * 94, self.right, 188)], "#E4BF94")
        self.box(self.w * 0.05, self.h * 0.22, self.w * 0.36, 20, "#96603A")
        for i, (color, tall) in enumerate((("#D8483F", 80), ("#5FB36B", 110), ("#4B8FD4", 70), ("#F6CB45", 100))):
            self.box(self.w * (0.07 + i * 0.085), self.h * 0.22 - tall, 80, tall, color, radius=14)
        self.window(self.w * 0.62, self.h * 0.1, self.w * 0.24, self.h * 0.26)

    def paint_bank(self):
        self.room("#8F9BB3", "#6C6F86", "#8893AC")
        x, y, r = self.w * 0.5, self.h * 0.4, min(560, self.w * 0.6)
        self.shape("circle", x, y, r, r, "#6E7B92", 8)
        self.shape("circle", x, y, r * 0.84, r * 0.84, "#A5B1C6", 6)
        self.shapes("circle", [(x + r * 0.46 * cx, y + r * 0.46 * cy, 30, 30) for cx, cy in ((1, 0), (0.7, 0.7), (0, 1), (-0.7, 0.7), (-1, 0), (-0.7, -0.7), (0, -1), (0.7, -0.7))], "#E7AE2F", 4)
        for i, n in enumerate((4, 3, 2)):
            for side in (0.06, 0.86):
                self.boxes([(self.w * side + (j + i / 2) * 50 - 80, self.g - 84 - i * 30, 46, 28) for j in range(n)], "#F2C14E", 4)

    def paint_laboratory(self):
        self.room("#9FC4B8", "#6E7D8C", "#97BDB1")
        for y in (0.2, 0.42):
            self.box(self.left, self.h * y, self.right + 100, 20, "#6B8794")
            for i in range(9):
                color = self.chance.choice(("#D8483F", "#8A5CC9", "#5FB36B", "#F6CB45", "#4B8FD4"))
                x, tall = self.w * (i + 0.3) / 9, self.chance.uniform(70, 130)
                self.box(x + 16, self.h * y - tall - 26, 24, 40, "#E9F3F2", 4)
                self.box(x, self.h * y - tall, 56, tall, color, radius=20)

    def paint_court(self):
        self.room("#D8C7A6", "#8A5B40")
        for x in (0.05, 0.27, 0.73, 0.95):
            self.box(self.w * x - 45, self.h * 0.1, 90, self.g - self.h * 0.1 - 60, "#F5EDDC")
            self.boxes([(self.w * x - 25, self.h * 0.13, 10, self.g - self.h * 0.13 - 90), (self.w * x + 14, self.h * 0.13, 10, self.g - self.h * 0.13 - 90)], "#D6C8AC")
            self.box(self.w * x - 62, self.h * 0.07, 124, 36, "#E8DBBF")
        self.box(self.w * 0.36, self.g - 330, self.w * 0.28, 280, "#7A4A30")
        self.box(self.w * 0.345, self.g - 350, self.w * 0.31, 34, "#96603A")

    def paint_stage(self):
        self.room("#3D2A55", "#A8683F")
        self.layer(sway=40, period=5000)
        x = self.w * 0.5
        self.path(f"M {x - 60:.0f} {self.top} L {x + 60:.0f} {self.top} L {x + self.w * 0.24:.0f} {self.g} L {x - self.w * 0.24:.0f} {self.g} Z", "#FFF1B033", 0, plain=True)
        self.layer(sway=5, period=4000)
        for side in (0, 1):
            edge = self.left if not side else self.right
            for i in range(3):
                x = edge + (1 if not side else -1) * (40 + i * self.w * 0.055)
                self.box(x - 60, self.top, 120, self.g - self.top - 20, "#B5302E", radius=30)
        self.shapes("circle", [(x, self.h * 0.03, 210, 200) for x in range(self.left, self.right + 100, 190)], "#D8483F")

    def paint_bedroom(self):
        self.room("#7E8FC0", "#8A5F4B", "#7788BA")
        self.window(self.w * 0.38, self.h * 0.1, self.w * 0.24, self.h * 0.32, "#1E2A5E")
        self.shape("moon", self.w * 0.56, self.h * 0.2, 46, 66, "#FBE9A9", 0, plain=True)
        self.box(self.w * 0.08, self.h * 0.16, 170, 200, "#F08FB4")
        self.shape("heart", self.w * 0.08 + 85, self.h * 0.16 + 100, 90, 80, "#D8483F")
        self.shape("circle", self.w * 0.5, self.g + 40, self.w * 0.5, 100, "#C86A7E")


def behind(place, width, height, ground, time="day", look=None, seed=1):
    """The layers behind the things of a scene, and those in front of them."""
    painter = Painter(width, height, ground, "day" if place in INDOORS else time, look or {}, seed)
    layers = painter.paint(place)
    painter.layers = []
    if hasattr(painter, "front_" + place):
        getattr(painter, "front_" + place)()
    return layers, painter.layers

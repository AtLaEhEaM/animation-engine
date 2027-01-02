"""Draws the places where Balthazar and Octavius talk: templates/scenes/<place>.json and <place>.portrait.json.

Usage: python tools/make_places.py

Every place has the marks, layers, presets and main monitor of the technical studio, so a video can move from one to
another without any other change. What makes the depth is that a place is painted on a few sheets, one behind the other.
orchestrator/pipeline/places.py says how far away each sheet is and what moves on it; both files use the same names.
Colours are names from the theme wherever the colour scheme of the video should show, and hexadecimal for real things.
"""
import json, math, random
from pathlib import Path

SCENES = Path(__file__).resolve().parent.parent / "templates/scenes"
OVER = 520  # Far sheets reach this much beyond the picture, because they slide.
BOOKS = ("#E4572E", "#F3A712", "#2E86AB", "#A23B72", "#F7EFDC", "#5FAD56", "#D1495B", "#3B6FA0")


def rounded(value):
    return round(value, 1)


class Sheet:
    """One object of a scene. Everything on it is given in the coordinates of the stage."""

    def __init__(self, id, layer="background", z=0, role="decoration"):
        self.id, self.layer, self.z, self.role, self.art, self.box, self.paint = id, layer, z, role, [], None, None

    def add(self, shape, fill=None, stroke=None, width=5, **fields):
        self.art.append({"shape": shape, **fields, **({"fill": fill} if fill else {}), **({"stroke": stroke, "stroke_width": width} if stroke else {})})
        return self

    def rect(self, x, y, w, h, fill, stroke=None, width=5, r=0, turn=0):
        return self.add("rect", fill, stroke, width, at=[x + w / 2, y + h / 2], size=[w, h], corner_radius=r, **({"rotation": turn} if turn else {}))

    def ellipse(self, x, y, w, h, fill, stroke=None, width=5):
        return self.add("ellipse", fill, stroke, width, at=[x, y], size=[w, h])

    def line(self, *points, color="ink", width=5):
        return self.add("line" if len(points) == 2 else "polyline", None, color, width, points=[list(p) for p in points])

    def path(self, d, fill=None, stroke=None, width=5):
        """`d` is SVG path data as a list of letters and numbers."""
        return self.add("path", fill, stroke, width, path=" ".join(str(rounded(p)) if not isinstance(p, str) else p for p in d))

    def shape(self, points, fill=None, stroke=None, width=5):
        first, *others = points
        return self.path(["M", *first, *(n for p in others for n in ("L", *p)), "Z"], fill, stroke, width)

    def glow(self, x, y, size, color="#FFF3C4", steps=4, strength=0x16):
        for i in range(steps, 0, -1):
            self.ellipse(x, y, size * i / steps, size * i / steps, f"{color}{strength:02X}")
        return self

    def json(self, area):
        x, y, w, h = self.box or area
        art = []
        for each in self.art:
            each = dict(each)
            at = each.get("at", [0, 0])
            each["at"] = [rounded(at[0] - x), rounded(at[1] - y)]
            for name in ("size", "corner_radius", "stroke_width"):
                if name in each:
                    each[name] = [rounded(max(0.1, v)) for v in each[name]] if name == "size" else rounded(each[name])
            if "points" in each:
                each["points"] = [[rounded(v) for v in point] for point in each["points"]]
            art.append(each)
        return {"id": self.id, "role": self.role, "placeholder_color": "#232B36", "layer": self.layer, "z": self.z, "box": {"x": rounded(x), "y": rounded(y), "width": rounded(w), "height": rounded(h)},
                **({"paint": self.paint} if self.paint else {}), **({"art": art} if art else {})}


class Room:
    """The measures of a picture, wide or upright, and the sheets of the place."""

    def __init__(self, tall):
        self.tall = tall
        base = json.loads((SCENES / ("technical_studio.portrait.json" if tall else "technical_studio.json")).read_text("utf-8"))
        self.base = base
        self.w, self.h = (1080, 1920) if tall else (1920, 1080)
        self.left, self.top = -self.w * 0.05, -self.h * 0.05
        self.right, self.bottom = self.w * 1.05, self.h * 1.05
        self.ground = 1550 if tall else 950   # Where the floor begins.
        self.screen = next(o for o in base["objects"] if o["id"] == "main_monitor")
        box = self.screen["box"]
        self.mx, self.my, self.mw, self.mh = box["x"], box["y"], box["width"], box["height"]
        self.sheets = []

    def sheet(self, *args, **fields):
        made = Sheet(*args, **fields)
        self.sheets.append(made)
        return made

    def backdrop(self, id, paint):
        """The sheet behind all others. It fills the picture wherever the camera is."""
        sheet = self.sheet(id, z=0, role="background")
        sheet.paint, sheet.box = paint, (self.left - OVER, self.top, self.right - self.left + 2 * OVER, self.bottom - self.top)
        return sheet

    def across(self, step, over=OVER):
        """Places from left to right, also beyond the picture."""
        x = self.left - over
        while x < self.right + over:
            yield x
            x += step

    def json(self, id, title):
        area = (self.left, self.top, self.right - self.left, self.bottom - self.top)
        base = self.base
        return {**{k: base[k] for k in ("schema_version", "kind")}, "id": id, "title": title, **({"orientation": "portrait"} if self.tall else {}), "bounds": base["bounds"], "layers": base["layers"], "marks": base["marks"],
                "objects": [s.json(area) for s in self.sheets] + [self.screen], "framings": base["framings"], "variants": base["variants"]}


def boards(sheet, room, fill="floor", seam="floor_shade", rows=(0, 42, 104, 190)):
    """A wooden floor, whose rows get wider towards the viewer."""
    left, wide, depth = room.left - OVER / 2, room.right - room.left + OVER, room.bottom - room.ground
    scale = depth / 184
    sheet.rect(left, room.ground, wide, depth, fill)
    for i, row in enumerate(rows):
        y = room.ground + row * scale
        if row:
            sheet.line((left, y), (left + wide, y), color=seam, width=5 + i)
        following = rows[i + 1] * scale if i + 1 < len(rows) else depth
        for x in range(int(left) + 150 * i, int(left + wide), 460 + 60 * i):
            sheet.line((x, y), (x - 14 * i, room.ground + following), color=seam, width=4 + i)
    sheet.rect(left, room.ground, wide, 16, "#00000030")
    sheet.line((left, room.ground), (left + wide, room.ground), width=8)


def books(sheet, chance, x, y, wide, tall, width=5):
    """A row of books that stand on y."""
    end = x + wide
    while x < end - 16:
        w = min(chance.uniform(18, 34), end - x)
        h = tall * chance.uniform(0.66, 0.96)
        sheet.rect(x, y - h, w, h, chance.choice(BOOKS), "ink", width, 3)
        if chance.random() < 0.5:
            sheet.rect(x + 4, y - h * 0.8, max(1, w - 8), h * 0.09, "#FFFFFF90")
        x += w


def lamp(sheet, x, top, length, color, size=74):
    sheet.line((x, top), (x, top + length), width=6)
    sheet.path(["M", x - size, top + length + size * 0.8, "Q", x - size * 0.8, top + length, x, top + length, "Q", x + size * 0.8, top + length, x + size, top + length + size * 0.8, "Z"], color, "ink", 6)
    sheet.ellipse(x, top + length + size * 0.84, size * 0.62, size * 0.34, "#FFF3C4", "ink", 5)


def veil(room, id, z, color, strong=1.0):
    """Light air in front of what is behind the two, so that they stand out from it. It is thickest at the floor."""
    sheet, height = room.sheet(id, z=z), room.ground - room.top
    for share, strength in ((1, 0x14), (0.72, 0x10), (0.45, 0x12)):
        sheet.rect(room.left - OVER, room.ground - height * share, room.right - room.left + 2 * OVER, height * share, f"{color}{round(strength * strong):02X}")


def screws(sheet, x, y, w, h):
    for cx, cy in ((x, y), (x + w, y), (x, y + h), (x + w, y + h)):
        sheet.ellipse(cx, cy, 16, 16, "#C9D1DA", "ink", 4)


# ---- The places ----

def loft(room):
    """The studio at home: big windows over the town, a desk, plants."""
    chance = random.Random(4)
    horizon = room.ground - 330
    sky = room.backdrop("loft_sky", "accent")
    w = room.right - room.left + 2 * OVER
    sky.rect(room.left - OVER, room.top, w, horizon - room.top + 60, "#FFFFFF66")
    sky.rect(room.left - OVER, horizon - 190, w, 250, "#FFFFFF55")
    clouds = room.sheet("loft_clouds", z=1)
    for i, x in enumerate(room.across(430)):
        y = room.top + 150 + chance.uniform(0, 210)
        clouds.path(["M", x, y, "C", x + 10, y - 50, x + 80, y - 60, x + 100, y - 24, "C", x + 130, y - 76, x + 220, y - 50, x + 210, y, "Z"], "#FFFFFF")
    town = room.sheet("loft_town", z=2)
    x = room.left - OVER
    while x < room.right + OVER:
        wide, tall = chance.uniform(80, 150), chance.uniform(110, 330)
        town.rect(x, horizon - tall, wide, tall + 200, chance.choice(("wall_shade", "line", "pattern_2")), "ink", 4)
        for wx in range(int(x + 16), int(x + wide - 22), 32):
            for wy in range(int(horizon - tall + 20), int(horizon - 10), 46):
                if chance.random() < 0.6:
                    town.rect(wx, wy, 15, 24, "#FFF3C4")
        x += wide + chance.uniform(-4, 26)
    trees = room.sheet("loft_trees", z=3)
    for x in room.across(120):
        size = chance.uniform(130, 200)
        trees.ellipse(x, horizon + 40, size, size, chance.choice(("#4E9F5B", "#6CBF6A", "#3F8A55")), "ink", 5)
    # The wall is built around the windows.
    wall = room.sheet("loft_wall", z=4)
    top, sill = room.top + 120, room.ground - 330
    wide = 470 if not room.tall else 500
    left = room.left - OVER / 2
    windows = [(room.left + 30, wide), (room.right - 30 - wide, wide)] if not room.tall else [(room.w / 2 - 505, wide - 20), (room.w / 2 + 25, wide - 20)]
    now = left
    for x, size in [*windows, (room.right + OVER / 2, 0)]:
        wall.rect(now, room.top, x - now, room.ground - room.top, "wall")
        if size:
            wall.rect(x, room.top, size, top - room.top, "wall")
            wall.rect(x, sill, size, room.ground - sill, "wall")
        now = x + size
    for x in room.across(150, OVER / 2):
        wall.line((x, sill + 70), (x, room.ground), color="wall_shade", width=6)
    wall.rect(left, sill + 60, room.right - room.left + OVER, 16, "wood", "ink", 6)
    wall.rect(left, room.ground - 34, room.right - room.left + OVER, 34, "wood", "ink", 6)
    for x, size in windows:
        wall.shape([(x + size * 0.12, top), (x + size * 0.3, top), (x + size * 0.02, sill - 120), (x + 0.001, sill - 200)], "#FFFFFF30")
        for bar in (0, 0.5, 1):
            wall.line((x + size * bar, top), (x + size * bar, sill), color="ink", width=24)
            wall.line((x + size * bar, top), (x + size * bar, sill), color="wood", width=13)
        for y in (top, (top + sill) / 2, sill):
            wall.line((x - 8, y), (x + size + 8, y), color="ink", width=24)
            wall.line((x - 8, y), (x + size + 8, y), color="wood", width=13)
    things = room.sheet("loft_things", z=5)
    for x, size in windows:
        things.rect(x + 40, sill - 46, 60, 46, "danger", "ink", 5, 6)
        things.path(["M", x + 70, sill - 46, "C", x + 10, sill - 90, x + 20, sill - 140, x + 44, sill - 150, "C", x + 64, sill - 120, x + 66, sill - 80, x + 70, sill - 46, "Z"], "#4E9F5B", "ink", 5)
        things.path(["M", x + 70, sill - 46, "C", x + 130, sill - 76, x + 128, sill - 130, x + 104, sill - 146, "C", x + 80, sill - 118, x + 72, sill - 80, x + 70, sill - 46, "Z"], "#6CBF6A", "ink", 5)
        books(things, chance, x + size - 190, sill - 6, 150, 84)
    if not room.tall:  # What hangs behind the screen is seen in the shots of one character.
        x, y = 470, 400
        things.rect(x, y - 180, 210, 270, "#F7EFDC", "ink", 7, 4).rect(x + 18, y - 162, 174, 150, "accent", "ink", 5).ellipse(x + 105, y - 88, 96, 96, "warn", "ink", 5).rect(x + 30, y + 14, 150, 16, "ink").rect(x + 50, y + 44, 110, 12, "danger")
        things.ellipse(860, 330, 190, 190, "wood", "ink", 7).ellipse(860, 330, 150, 150, "#F7EFDC", "ink", 5).line((860, 330), (860, 276), width=9).line((860, 330), (900, 350), width=9).ellipse(860, 330, 16, 16, "danger")
        books(things, chance, 760, 560, 200, 90)
        things.rect(735, 560, 250, 20, "wood", "ink", 6, 4)
        things.rect(1080, 250, 370, 280, "wood", "ink", 7, 6).rect(1098, 268, 334, 244, "#D9A066", "ink", 4)
        for i, color in enumerate(("#F9E27D", "#9BE3C0", "#FFB3C7", "#A6D8FF", "#F9E27D", "#FFB3C7")):
            nx, ny = 1116 + 104 * (i % 3), 286 + 112 * (i // 3)
            things.rect(nx, ny, 84, 84, color, "ink", 4, 2, (-4, 3, 5, 2, -5, -2)[i]).line((nx + 14, ny + 32), (nx + 66, ny + 32), width=4).line((nx + 14, ny + 52), (nx + 50, ny + 52), width=4)
            things.ellipse(nx + 42, ny + 6, 15, 15, "danger", "ink", 3)
    for i in range(15):
        x = room.left + (room.right - room.left) / 14 * i
        sag = 50 * (1 - ((i - 7) / 7) ** 2)
        things.shape([(x - 30, room.top + 44 + sag), (x + 30, room.top + 44 + sag), (x, room.top + 108 + sag)], ("accent", "warn", "danger", "ok")[i % 4], "ink", 5)
    floor = room.sheet("loft_floor", z=6)
    boards(floor, room)
    floor.ellipse(room.w / 2, room.ground + (room.bottom - room.ground) * 0.55, room.w * 0.74, (room.bottom - room.ground) * 0.72, "danger", "ink", 7)
    floor.ellipse(room.w / 2, room.ground + (room.bottom - room.ground) * 0.55, room.w * 0.64, (room.bottom - room.ground) * 0.54, None, "warn", 8)
    desk = room.sheet("loft_desk", "desk")
    x, y, wide = room.mx + 60, room.ground - 150 + (room.tall and -20), room.mw - 120
    for leg in (x + 40, x + wide - 60):
        desk.rect(leg, y + 20, 26, room.ground + 40 - y, "wood", "ink", 6)
    desk.rect(x + wide - 300, y + 20, 200, 110, "wood", "ink", 6, 6).ellipse(x + wide - 200, y + 76, 22, 22, "warn", "ink", 4)
    desk.rect(x, y, wide, 30, "wood", "ink", 7, 8)
    desk.rect(x + 280, y - 22, 280, 22, "#F7EFDC", "ink", 5, 6).line((x + 294, y - 11), (x + 546, y - 11), width=3)
    desk.rect(x + 90, y - 26, 130, 26, "#2E86AB", "ink", 5, 3).rect(x + 100, y - 50, 116, 24, "#F3A712", "ink", 5, 3)
    desk.rect(x + 660, y - 60, 46, 60, "danger", "ink", 5, 7)
    near = room.sheet("loft_near", "foreground")
    for side, x in ((1, room.left - 60), (-1, room.right + 60)):
        for i, (dx, dy) in enumerate(((90, -330), (190, -250), (40, -420), (240, -130))):
            tip = (x + side * dx, room.bottom + dy)
            near.path(["M", x, room.bottom + 30, "Q", x + side * dx * 0.1, room.bottom + dy * 0.8, *tip, "Q", x + side * dx * 1.1, room.bottom + dy * 0.3, x + side * 70, room.bottom + 30, "Z"], ("#2F6B45", "#3F8A55")[i % 2], "ink", 7)


def server_room(room):
    """Corridors of machines, thousands of lights, cables everywhere."""
    chance = random.Random(8)
    room.backdrop("servers_dark", "background")
    far = room.sheet("servers_far", z=1)
    ground = room.ground
    ceiling = room.top + (170 if not room.tall else 260)
    far.rect(room.left - OVER, ceiling, room.right - room.left + 2 * OVER, ground - ceiling, "pattern")
    lights = [room.sheet(f"servers_far_lights_{i}", z=2) for i in (1, 2)]
    for x in room.across(128):
        far.rect(x + 6, ceiling + 130, 112, ground - ceiling - 130, "background", "ink", 4, 4)
        for y in range(int(ceiling + 160), int(ground - 40), 44):
            far.rect(x + 18, y, 88, 24, "pattern_2", None, 0, 3)
            lights[chance.randrange(2)].ellipse(x + 30 + 14 * chance.randrange(5), y + 12, 9, 9, chance.choice(("ok", "accent", "warn")))
    far.rect(room.left - OVER, ceiling + 90, room.right - room.left + 2 * OVER, 26, "line", "ink", 4)
    haze = room.sheet("servers_haze", z=3)
    for i in range(5):
        haze.rect(room.left - OVER, ground - 90 * (i + 1), room.right - room.left + 2 * OVER, 90 * (i + 1), "#7FD6FF0E")
    # Machines nearby, in pairs with a gap that shows the ones behind.
    racks = room.sheet("servers_racks", z=4)
    leds = [room.sheet(f"servers_lights_{i}", z=5) for i in (1, 2, 3)]
    wide, top = 250, ceiling + 30
    xs = [room.left - 330, room.left - 60, room.left + 215, room.right - 465, room.right - 190, room.right + 80] if not room.tall else [room.left - 270, room.left - 10, room.w / 2 - 125, room.right - 240, room.right + 20]
    for n, x in enumerate(xs):
        racks.rect(x, top, wide, ground - top + 14, "line", "ink", 8, 10)
        racks.rect(x + 18, top + 22, wide - 36, ground - top - 40, "background", "ink", 5, 4)
        y = top + 34
        while y < ground - 70:
            kind = chance.randrange(4)
            tall = (44, 44, 66, 30)[kind]
            racks.rect(x + 26, y, wide - 52, tall - 6, ("pattern_2", "#39465C", "pattern_2", "wall_shade")[kind], "ink", 4, 4)
            if kind == 2:
                for i in range(5):
                    racks.rect(x + 36 + i * 36, y + 10, 26, tall - 26, "background", None, 0, 3)
            elif kind == 3:
                racks.line((x + 40, y + 12), (x + wide - 40, y + 12), color="ink", width=4)
            else:
                racks.rect(x + 36, y + 11, 74, 15, "background", None, 0, 3)
            for i in range(3):
                if kind < 2:
                    leds[chance.randrange(3)].ellipse(x + 132 + i * 24, y + 19, 13, 13, chance.choice(("ok", "ok", "accent", "warn", "danger")), "ink", 3)
            y += tall
        racks.rect(x + 8, top + 8, 12, ground - top - 10, "#FFFFFF2A")
    veil(room, "servers_veil", 6, "#9FE3FF")
    floor = room.sheet("servers_floor", z=7)
    left, right, depth = room.left - OVER / 2, room.right + OVER / 2, room.bottom - ground
    floor.rect(left, ground, right - left, depth, "wall_shade")
    middle = room.w / 2
    for i in range(-14, 15):
        floor.line((middle + i * 120, ground), (middle + i * 190, room.bottom), color="line", width=5)
    for share in (0.2, 0.52, 1):
        floor.line((left, ground + depth * share), (right, ground + depth * share), color="line", width=6)
    floor.rect(left, ground, right - left, 22, "#00000040").line((left, ground), (right, ground), width=8)
    for x in (middle - 420, middle + 210):
        floor.ellipse(x + 105, ground + depth * 0.36, 210, 22, "#7FD6FF50")
    pipes = room.sheet("servers_pipes", z=8)
    pipes.rect(left, room.top, right - left, 120, "pattern", "ink", 6)
    for i, color in enumerate(("danger", "accent", "warn")):
        y = room.top + 78 + i * 26
        pipes.line((left, y), (right, y), color="ink", width=24).line((left, y), (right, y), color=color, width=14)
    for x in room.across(420, OVER / 2):
        pipes.rect(x, room.top + 56, 34, 104, "wall_shade", "ink", 5, 5)
    for x in (room.mx + 170, room.mx + room.mw - 170):
        pipes.line((x, room.top + 100), (x, room.my), color="ink", width=30).line((x, room.top + 100), (x, room.my), color="wall_shade", width=18)
    cart = room.sheet("servers_cart", "desk")
    x, y = middle - 250, ground - 130
    cart.rect(x + 30, y + 26, 440, 104, "wall_shade", "ink", 6, 8)
    for i in range(3):
        cart.rect(x + 50 + 138 * i, y + 48, 122, 60, "background", "ink", 5, 5)
        cart.ellipse(x + 70 + 138 * i, y + 78, 14, 14, ("ok", "warn", "danger")[i], "ink", 3)
    cart.rect(x, y, 500, 28, "line", "ink", 6, 6)
    cart.ellipse(x + 90, ground + 22, 52, 52, "ink").ellipse(x + 410, ground + 22, 52, 52, "ink").ellipse(x + 90, ground + 22, 20, 20, "wall_shade").ellipse(x + 410, ground + 22, 20, 20, "wall_shade")
    cart.rect(x + 160, y - 14, 180, 14, "#F7EFDC", "ink", 5, 4)
    near = room.sheet("servers_near", "foreground")
    for i, (x, dip, color) in enumerate(((room.left - 260, 250, "danger"), (room.left - 200, 190, "accent"), (room.right - 330, 230, "warn"), (room.right - 280, 160, "ok"))):
        for thick, paint in ((30, "ink"), (18, color)):
            near.path(["M", x, room.top - 20, "C", x + 60, room.top + dip * 1.35, x + 420, room.top + dip * 1.35, x + 560, room.top - 20], None, paint, thick)


def city_night(room):
    """A roof over the town at night, with a billboard."""
    chance = random.Random(21)
    ground = room.ground
    sky = room.backdrop("city_sky", "background")
    left, wide = room.left - OVER, room.right - room.left + 2 * OVER
    for i in range(6):
        y = room.top + (ground - room.top) * (0.2 + 0.13 * i)
        sky.rect(left, y, wide, room.bottom - y, ("#FF7AC612", "#FF9F4516")[i > 3])
    stars = [room.sheet(f"city_stars_{i}", z=1) for i in (1, 2)]
    for _ in range(90 if not room.tall else 110):
        size = chance.choice((5, 6, 8, 11))
        stars[chance.randrange(2)].ellipse(chance.uniform(left, left + wide), room.top + (ground - room.top) * 0.62 * chance.random() ** 1.3, size, size, "#FFFFFF")
    moon = room.sheet("city_moon", z=2)
    x, y = (250, 190) if not room.tall else (860, 200)
    moon.glow(x, y, 420).ellipse(x, y, 170, 170, "#FFF3C4", "ink", 6)
    for dx, dy, size in ((-34, -22, 40), (24, 24, 28), (30, -36, 20), (-20, 40, 18)):
        moon.ellipse(x + dx, y + dy, size, size, "#E8D79A")
    clouds = room.sheet("city_clouds", z=3)
    for x in room.across(640):
        y = room.top + chance.uniform(170, 420)
        clouds.path(["M", x, y, "C", x + 20, y - 56, x + 110, y - 66, x + 140, y - 26, "C", x + 180, y - 84, x + 300, y - 52, x + 290, y, "Z"], "#FFFFFF20")

    def skyline(id, z, low, high, paints, lit, step, edge, base=0):
        sheet = room.sheet(id, z=z)
        x = left
        while x < left + wide:
            w, h = chance.uniform(*step), chance.uniform(low, high)
            paint, y = chance.choice(paints), ground - base - h
            roof = chance.randrange(4)
            if roof == 0:
                sheet.rect(x + w * 0.2, y - 34, w * 0.6, 40, paint, "ink", edge)
            elif roof == 1:
                sheet.line((x + w / 2, y), (x + w / 2, y - 90), width=edge + 2).ellipse(x + w / 2, y - 92, 12, 12, "danger")
            elif roof == 2:
                sheet.shape([(x, y + 2), (x + w / 2, y - 60), (x + w, y + 2)], paint, "ink", edge)
            sheet.rect(x, y, w, h + base + 40, paint, "ink", edge)
            size = step[0] / 6
            for wx in range(int(x + size * 0.8), int(x + w - size * 1.3), int(size * 1.9)):
                for wy in range(int(y + size), int(ground - base * 0.3), int(size * 2.5)):
                    if chance.random() < lit:
                        sheet.rect(wx, wy, size, size * 1.4, chance.choice(("#FFE9A3", "#FFE9A3", "warn", "accent")))
            x += w + chance.uniform(-6, 16)

    skyline("city_far", 4, 300, 620, ("pattern",), 0.35, (90, 150), 3, 60)
    haze = room.sheet("city_haze", z=5)
    for i in range(4):
        haze.rect(left, ground - 110 * (i + 1), wide, 110 * (i + 1), "#FF9FD012")
    skyline("city_mid", 6, 150, 430, ("pattern_2", "line"), 0.45, (130, 220), 5)
    veil(room, "city_veil", 7, "#C9B8FF")
    roof = room.sheet("city_roof", z=8)
    left, wide = room.left - OVER / 2, room.right - room.left + OVER
    roof.rect(left, ground - 96, wide, 110, "wall_shade", "ink", 7)
    for i, x in enumerate(room.across(96, OVER / 2)):
        roof.rect(x, ground - 74, 84, 26, "wall", "ink", 3, 3).rect(x + 44, ground - 42, 84, 26, "wall", "ink", 3, 3)
    roof.rect(left, ground - 118, wide, 28, "wall", "ink", 6)
    roof.rect(left, ground, wide, room.bottom - ground, "floor_shade")
    for _ in range(90):
        roof.ellipse(chance.uniform(left, left + wide), chance.uniform(ground + 16, room.bottom), chance.uniform(8, 26), 5, "#FFFFFF1C")
    roof.line((left, ground), (left + wide, ground), width=8)
    frame = room.sheet("city_billboard", "wall")
    x1, x2, y = room.mx + 110, room.mx + room.mw - 110, room.my + room.mh
    for x in (x1, x2):
        frame.line((x, y - 20), (x, ground + 6), width=36).line((x, y - 20), (x, ground + 6), color="line", width=22)
    frame.line((x1, y + 40), (x2, ground - 20), width=18).line((x1, y + 40), (x2, ground - 20), color="line", width=8).line((x2, y + 40), (x1, ground - 20), width=18).line((x2, y + 40), (x1, ground - 20), color="line", width=8)
    for i in range(4):
        x = room.mx + room.mw * (0.14 + 0.24 * i)
        frame.line((x, room.my - 10), (x, room.my - 58), (x + 26, room.my - 72), width=9)
        frame.shape([(x + 8, room.my - 82), (x + 60, room.my - 64), (x + 44, room.my - 40), (x + 2, room.my - 62)], "warn", "ink", 5)
    tank = room.sheet("city_tank", "desk")
    x = room.right - 330 if not room.tall else room.right - 250
    vent = room.left + (560 if not room.tall else 420)
    tank.rect(vent, ground - 82, 120, 92, "line", "ink", 6, 6)
    for i in range(3):
        tank.line((vent + 14, ground - 60 + 22 * i), (vent + 106, ground - 60 + 22 * i), width=5)
    tank.rect(vent + 420, ground - 60, 160, 70, "wall", "ink", 6, 6).ellipse(vent + 500, ground - 24, 54, 54, "pattern_2", "ink", 5)
    near = room.sheet("city_near", "foreground")
    y, count = room.top + 6, 12
    span = (room.right - room.left + 240) / count
    for i in range(count):
        a = room.left - 120 + span * i
        near.path(["M", a, y + 40, "Q", a + span / 2, y + 110, a + span, y + 40], None, "ink", 6)
        near.glow(a + span / 2, y + 96, 90, ("#FFE9A3", "#FFB3D9", "#A6F0FF")[i % 3], 3, 0x22).ellipse(a + span / 2, y + 96, 26, 32, ("#FFE9A3", "#FFB3D9", "#A6F0FF")[i % 3], "ink", 4)


def library(room):
    """A hall of books with high windows."""
    chance = random.Random(33)
    ground = room.ground
    hall = room.backdrop("library_hall", "wall_shade")
    left, wide = room.left - OVER, room.right - room.left + 2 * OVER
    hall.rect(left, room.top, wide, room.bottom - room.top, "#3A1E1466")
    arches = room.sheet("library_arches", z=1)
    for x in room.across(400):
        top = room.top + (210 if not room.tall else 300)
        for grow, fill in ((26, "wood"), (0, "#FFE9B0")):
            arches.path(["M", x + 80 - grow, ground, "L", x + 80 - grow, top + 120, "Q", x + 80 - grow, top - 20 - grow, x + 200, top - 20 - grow, "Q", x + 320 + grow, top - 20 - grow, x + 320 + grow, top + 120, "L", x + 320 + grow, ground, "Z"], fill, "ink", 5)
        arches.line((x + 200, top - 20), (x + 200, ground), color="wood", width=12)
        for y in range(int(top + 120), int(ground), 150):
            arches.line((x + 80, y), (x + 320, y), color="wood", width=10)
    beams = room.sheet("library_beams", z=2)
    for x in room.across(400):
        beams.shape([(x + 100, room.top + 200), (x + 310, room.top + 200), (x + 620, room.bottom), (x + 240, room.bottom)], "#FFF3C422")
    back = room.sheet("library_back", z=3)
    low = room.my + 210 if not room.tall else room.my + 330
    back.rect(left, low, wide, ground - low, "wood", "ink", 6)
    for y in range(int(low + 96), int(ground), 104):
        for x in room.across(330):
            books(back, chance, x + 16, y, 300, 78, 3)
        back.rect(left, y, wide, 14, "wood", "ink", 4)
    for x in room.across(330):
        back.rect(x - 8, low, 22, ground - low, "wood", "ink", 5)
    back.rect(left, low, wide, ground - low, "#2A141444")
    # Tall shelves close by, on both sides of the screen.
    shelves = room.sheet("library_shelves", z=4)
    for x, w in (((room.left - 190, 560), (room.right - 370, 560)) if not room.tall else ((room.left - 160, 400), (room.right - 240, 400))):
        shelves.rect(x, room.top + 40, w, ground - room.top - 30, "wood", "ink", 9, 6)
        shelves.rect(x + 22, room.top + 70, w - 44, ground - room.top - 110, "#3A1E14", "ink", 5)
        for y in range(int(room.top + 204), int(ground - 20), 136):
            books(shelves, chance, x + 28, y, (w - 60) * chance.uniform(0.7, 1), 112, 5)
            shelves.rect(x + 14, y, w - 28, 18, "wood", "ink", 5)
        shelves.rect(x - 14, room.top + 18, w + 28, 40, "wood", "ink", 8, 6)
        shelves.rect(x + 6, room.top + 62, 9, ground - room.top - 80, "#FFFFFF30")
    ladder = room.sheet("library_ladder", z=5)
    x = room.left + (150 if not room.tall else 110)
    for dx in (0, 96):
        ladder.line((x + dx, room.top + 110), (x + dx + 70, ground + 26), width=26).line((x + dx, room.top + 110), (x + dx + 70, ground + 26), color="warn", width=14)
    for i in range(9):
        y = room.top + 170 + (ground - room.top - 170) / 9 * i
        move = 70 * (y - room.top - 110) / (ground + 26 - room.top - 110)
        ladder.line((x + move, y), (x + 96 + move, y), width=22).line((x + move, y), (x + 96 + move, y), color="warn", width=11)
    veil(room, "library_veil", 6, "#FFD9A0", 1.7)
    floor = room.sheet("library_floor", z=7)
    boards(floor, room)
    depth = room.bottom - ground
    floor.shape([(room.w * 0.2, ground + depth * 0.14), (room.w * 0.8, ground + depth * 0.14), (room.w * 0.95, room.bottom), (room.w * 0.05, room.bottom)], "danger", "ink", 7)
    floor.shape([(room.w * 0.23, ground + depth * 0.24), (room.w * 0.77, ground + depth * 0.24), (room.w * 0.89, room.bottom), (room.w * 0.11, room.bottom)], None, "warn", 8)
    frame = room.sheet("library_frame", "wall")
    frame.rect(room.mx - 44, room.my - 44, room.mw + 88, room.mh + 88, "warn", "ink", 8, 16).rect(room.mx - 26, room.my - 26, room.mw + 52, room.mh + 52, "wood", "ink", 5, 8)
    for x in (room.mx + 200, room.mx + room.mw - 200):
        frame.line((x, room.top), (x, room.my - 44), width=14)
    table = room.sheet("library_table", "desk")
    x, y, w = room.w / 2 - 330, ground - 130, 660
    table.rect(x + 50, y + 24, 34, 150, "wood", "ink", 6).rect(x + w - 84, y + 24, 34, 150, "wood", "ink", 6)
    table.rect(x, y, w, 32, "wood", "ink", 7, 8)
    for i, (dx, size) in enumerate(((60, 150), (72, 126), (64, 140))):
        table.rect(x + dx, y - 28 * (i + 1), size, 28, BOOKS[i], "ink", 5, 4)
    table.path(["M", x + 270, y - 6, "Q", x + 320, y - 40, x + 372, y - 10, "Q", x + 424, y - 40, x + 476, y - 6, "Z"], "#F7EFDC", "ink", 5).line((x + 372, y - 10), (x + 372, y - 2), width=5)
    table.line((x + 580, y), (x + 580, y - 62), width=10).path(["M", x + 530, y - 62, "Q", x + 580, y - 124, x + 630, y - 62, "Z"], "ok", "ink", 6)
    lamps = room.sheet("library_lamps", z=8)
    for x in ((room.mx - 190, room.mx + room.mw + 190) if not room.tall else (170, 910)):
        lamps.glow(x, room.top + 210, 380, "#FFE9A3", 4, 0x1E)
        lamp(lamps, x, room.top, 130, "ok")
    near = room.sheet("library_near", "foreground")
    for side, x in ((1, room.left - 90), (-1, room.right - 130)):
        y = room.bottom + 6
        for i in range(4 if side > 0 else 3):
            w, h = 220 - 14 * i, 46
            near.rect(x + chance.uniform(-12, 12), y - h * (i + 1), w, h, BOOKS[(i * 3 + (side > 0)) % 8], "ink", 7, 6)


def inside_computer(room):
    """A town made of chips, seen from the main board."""
    chance = random.Random(55)
    ground = room.ground
    case = room.backdrop("chips_case", "background")
    left, wide = room.left - OVER, room.right - room.left + 2 * OVER
    for x in room.across(74):
        for y in range(int(room.top + 30), int(ground * 0.5), 74):
            case.ellipse(x + (37 if (y // 74) % 2 else 0), y, 26, 26, "pattern")
    traces = room.sheet("chips_traces", z=1)
    traces.rect(left, room.top + (ground - room.top) * 0.42, wide, ground, "pattern")
    for i, x in enumerate(room.across(88)):
        y = room.top + (ground - room.top) * chance.uniform(0.44, 0.7)
        bend = chance.choice((-60, 60))
        color = ("pattern_2", "accent", "pattern_2", "line")[i % 4]
        traces.line((x, y), (x, y + 110), (x + bend, y + 170), (x + bend, ground), color=color, width=9)
        traces.ellipse(x, y, 26, 26, "background", color, 8)
    far = room.sheet("chips_far", z=2)
    x = left
    while x < left + wide:
        w, h = chance.uniform(120, 240), chance.uniform(170, 430)
        y = ground - h
        for pin in range(int(y + 24), int(ground - 10), 36):
            far.line((x - 14, pin), (x + w + 14, pin), color="wall_shade", width=9)
        far.rect(x, y, w, h + 10, "pattern_2", "ink", 5, 8)
        far.rect(x + 14, y + 14, w - 28, 8, "#FFFFFF38", None, 0, 4)
        far.ellipse(x + 30, y + 46, 18, 18, "background")
        for i in range(3):
            far.rect(x + 28, y + 76 + 26 * i, (w - 56) * chance.uniform(0.4, 1), 10, "line")
        x += w + chance.uniform(34, 70)
    haze = room.sheet("chips_haze", z=3)
    for i in range(4):
        haze.rect(left, ground - 100 * (i + 1), wide, 100 * (i + 1), "#7CFFCF10")
    # Memory sticks and capacitors nearby.
    mid = room.sheet("chips_mid", z=4)
    spots = ((room.left - 180, 0), (room.left + 90, 1), (room.left + 330, 0), (room.right - 560, 1), (room.right - 330, 0), (room.right - 40, 1)) if not room.tall else ((room.left - 130, 0), (room.left + 130, 1), (room.w / 2 - 60, 0), (room.right - 330, 1), (room.right - 90, 0))
    for x, kind in spots:
        if kind:
            top = ground - 520 - 60 * chance.random()
            mid.rect(x, top, 190, ground - top + 10, "#2F8F5B", "ink", 7, 8)
            for i in range(4):
                mid.rect(x + 26, top + 30 + i * 108, 138, 84, "#1E2430", "ink", 5, 6).rect(x + 40, top + 48 + i * 108, 70, 9, "#C9D1DA")
            for i in range(7):
                mid.rect(x + 12 + i * 25, ground - 40, 15, 50, "#F3C64B", "ink", 3)
        else:
            top = ground - 260 - 130 * chance.random()
            mid.rect(x, top, 130, ground - top, "accent", "ink", 7, 10)
            mid.rect(x + 14, top + 20, 16, ground - top - 40, "#FFFFFF66", None, 0, 8).rect(x + 92, top + 10, 32, ground - top - 14, "background")
            mid.ellipse(x + 65, top + 6, 130, 40, "#C9D1DA", "ink", 7).line((x + 35, top + 6), (x + 95, top + 6), width=5).line((x + 65, top - 8), (x + 65, top + 20), width=5)
    fans = room.sheet("chips_fan_frame", z=5)
    fx, fy = (room.left + 150, room.top + 250) if not room.tall else (room.w / 2, room.top + 230)
    fans.rect(fx - 150, fy - 150, 300, 300, "wall_shade", "ink", 8, 26).ellipse(fx, fy, 268, 268, "background", "ink", 7)
    screws(fans, fx - 126, fy - 126, 252, 252)
    fan = room.sheet("chips_fan", z=6)
    fan.box = (fx - 130, fy - 130, 260, 260)
    for i in range(7):
        a = math.tau * i / 7
        at = lambda r, turn: (fx + r * math.cos(a + turn), fy + r * math.sin(a + turn))
        fan.path(["M", *at(26, 0), "Q", *at(90, -0.1), *at(122, 0.25), "Q", *at(128, 0.55), *at(112, 0.78), "Q", *at(70, 0.6), *at(26, 0.7), "Z"], "accent", "ink", 5)
    fan.ellipse(fx, fy, 74, 74, "warn", "ink", 6).ellipse(fx, fy - 18, 12, 12, "ink")
    floor = room.sheet("chips_floor", z=7)
    left, wide, depth = room.left - OVER / 2, room.right - room.left + OVER, room.bottom - ground
    floor.rect(left, ground, wide, depth, "#23774B")
    middle = room.w / 2
    for i in range(-9, 10):
        color = "#F3C64B" if i % 3 else "#7CE0A3"
        floor.line((middle + i * 130, ground), (middle + i * 140, ground + depth * 0.3), (middle + i * 140 + 46, ground + depth * 0.46), (middle + i * 210 + 46, room.bottom), color=color, width=8)
        floor.ellipse(middle + i * 140, ground + depth * 0.3, 30, 14, "#174F33", color, 6)
    floor.rect(left, ground, wide, 18, "#00000038").line((left, ground), (left + wide, ground), width=8)
    pulses = [room.sheet(f"chips_pulse_{i}", z=8) for i in (1, 2)]
    for i, sheet in enumerate(pulses):
        for x in room.across(520):
            sheet.ellipse(x + 260 * i, ground + depth * (0.2 + 0.5 * i), 64, 20, "#FFF3C4AA").ellipse(x + 260 * i, ground + depth * (0.2 + 0.5 * i), 34, 11, "#FFFFFF")
    stand = room.sheet("chips_stand", "wall")
    y = room.my + room.mh
    for x in (room.mx + 180, room.mx + room.mw - 180):
        for i in range(3):
            stand.line((x - 24 + 24 * i, y), (x - 24 + 24 * i, ground + 6), width=18).line((x - 24 + 24 * i, y), (x - 24 + 24 * i, ground + 6), color="#F3C64B", width=9)
    cpu = room.sheet("chips_cpu", "desk")
    x, y = middle - 210, ground - 96
    for i in range(9):
        cpu.rect(x + 18 + i * 44, y + 86, 18, 40, "#F3C64B", "ink", 4)
    cpu.rect(x - 14, y + 34, 448, 62, "#23774B", "ink", 6, 6).rect(x + 30, y, 360, 44, "#C9D1DA", "ink", 6, 8).rect(x + 46, y + 10, 150, 9, "#FFFFFF")
    near = room.sheet("chips_near", "foreground")
    for i, color in enumerate(("danger", "warn", "ok", "accent", "danger")):
        for thick, paint in ((24, "ink"), (15, color)):
            near.path(["M", room.right - 130 + i * 24, room.top - 30, "C", room.right - 170 + i * 24, room.top + 240, room.right + 80 + i * 24, room.top + 330, room.right + 130 + i * 24, room.top + 520], None, paint, thick)
    near.rect(room.left - 130, room.bottom - 190, 180, 240, "danger", "ink", 9, 14).ellipse(room.left - 40, room.bottom - 188, 180, 52, "#C9D1DA", "ink", 9)


def diner(room):
    """A kitchen with an open counter: orders come in, dishes go out."""
    chance = random.Random(77)
    ground = room.ground
    street = room.backdrop("diner_street", "pattern")
    left, wide = room.left - OVER, room.right - room.left + 2 * OVER
    horizon = ground - 330
    street.rect(left, room.top, wide, room.bottom - room.top, "#FF9F4530")
    houses = room.sheet("diner_houses", z=1)
    x = left
    while x < left + wide:
        w, h = chance.uniform(150, 240), chance.uniform(230, 420)
        houses.rect(x, horizon - h, w, h + 60, chance.choice(("pattern_2", "line", "background")), "ink", 5)
        for wx in range(int(x + 24), int(x + w - 40), 52):
            for wy in range(int(horizon - h + 28), int(horizon - 40), 76):
                houses.rect(wx, wy, 28, 42, chance.choice(("#FFE9A3", "#FFE9A3", "background")), "ink", 3)
        x += w + 6
    cars = room.sheet("diner_cars", z=2)
    cars.rect(left, horizon - 6, wide, 80, "background")
    for i, x in enumerate(room.across(700, 1500)):
        color = ("danger", "warn", "accent")[i % 3]
        y = horizon - 8
        cars.path(["M", x, y, "L", x + 4, y - 44, "L", x + 56, y - 48, "L", x + 86, y - 86, "L", x + 176, y - 86, "L", x + 210, y - 46, "L", x + 256, y - 38, "L", x + 260, y, "Z"], color, "ink", 6)
        cars.shape([(x + 72, y - 50), (x + 94, y - 76), (x + 126, y - 76), (x + 126, y - 50)], "#DDF3FF", "ink", 4).shape([(x + 138, y - 50), (x + 138, y - 76), (x + 170, y - 76), (x + 190, y - 50)], "#DDF3FF", "ink", 4)
        for wheel in (60, 200):
            cars.ellipse(x + wheel, y, 50, 50, "ink").ellipse(x + wheel, y, 20, 20, "#C9D1DA")
    wall = room.sheet("diner_wall", z=3)
    top = room.top + (150 if not room.tall else 280)
    left, wide = room.left - OVER / 2, room.right - room.left + OVER
    # One long window, and tiles below it.
    wall.rect(left, room.top, wide, top - room.top, "wall", "ink", 7)
    wall.rect(left, horizon + 10, wide, ground - horizon, "wall", "ink", 7)
    for row in range(5):
        for x in room.across(92, OVER / 2):
            wall.rect(x + (46 if row % 2 else 0), horizon + 46 + row * 58, 84, 50, "#FFFFFF50" if (int(x) // 92 + row) % 5 else "danger", "wall_shade", 3, 4)
    wall.rect(left, horizon, wide, 32, "#F7EFDC", "ink", 7)
    for x in room.across(480 if not room.tall else 380, OVER / 2):
        wall.rect(x, top, 30, horizon - top, "#F7EFDC", "ink", 6)
        wall.shape([(x + 90, top), (x + 160, top), (x + 80, horizon), (x + 34, horizon), (x + 34, top + 260)], "#FFFFFF1E")
    for i, x in enumerate(room.across(78, OVER / 2)):  # An awning.
        wall.path(["M", x, top - 40, "L", x + 78, top - 40, "L", x + 78, top + 36, "Q", x + 39, top + 80, x, top + 36, "Z"], ("danger", "#F7EFDC")[i % 2], "ink", 5)
    shelf = room.sheet("diner_shelf", z=4)
    for x in ((room.left + 20, room.right - 440) if not room.tall else (room.left + 40, room.right - 460)):
        y = horizon + 2
        shelf.rect(x + 20, y - 62, 80, 62, "#C9D1DA", "ink", 5, 8).line((x + 100, y - 46), (x + 136, y - 46), width=10).ellipse(x + 60, y - 66, 20, 14, "ink")
        for i, color in enumerate(("danger", "warn", "ok")):
            shelf.rect(x + 170 + 50 * i, y - 74, 36, 74, color, "ink", 5, 9).rect(x + 179 + 50 * i, y - 92, 18, 20, "#F7EFDC", "ink", 4, 3)
        for i in range(4):
            shelf.ellipse(x + 370, y - 10 - 12 * i, 92, 20, "#FFFFFF", "ink", 4)
    floor = room.sheet("diner_floor", z=5)
    depth = room.bottom - ground
    floor.rect(left, ground, wide, depth, "#F7EFDC")
    middle, shares = room.w / 2, (0, 0.16, 0.42, 0.8, 1.3)
    for row in range(4):
        a, b = shares[row], shares[row + 1]
        for i in range(-16, 16):
            if (i + row) % 2:
                x = lambda n, share: middle + n * (92 + 80 * share)
                floor.shape([(x(i, a), ground + depth * a), (x(i + 1, a), ground + depth * a), (x(i + 1, b), ground + depth * min(b, 1)), (x(i, b), ground + depth * min(b, 1))], "danger")
    floor.rect(left, ground, wide, 18, "#00000030").line((left, ground), (left + wide, ground), width=8)
    menu = room.sheet("diner_menu", "wall")
    menu.rect(room.mx - 40, room.my - 40, room.mw + 80, room.mh + 80, "wood", "ink", 8, 14)
    for x in (room.mx + 160, room.mx + room.mw - 160):
        menu.line((x, room.top), (x, room.my - 40), width=12)
    lights = [room.sheet(f"diner_bulbs_{i}", "wall", z=1) for i in (1, 2)]
    for i in range(25):
        x = room.mx - 20 + (room.mw + 40) / 24 * i
        for y in (room.my - 27, room.my + room.mh + 27):
            lights[i % 2].ellipse(x, y, 15, 15, "#FFF3C4", "ink", 3)
    counter = room.sheet("diner_counter", "desk")
    x, y, w = middle - 370, ground - 150, 740
    counter.rect(x + 20, y + 26, w - 40, 166, "danger", "ink", 7).rect(x + 20, y + 70, w - 40, 22, "#F7EFDC", "ink", 5).rect(x + 20, y + 140, w - 40, 22, "#F7EFDC", "ink", 5)
    counter.rect(x, y, w, 34, "#C9D1DA", "ink", 7, 12).rect(x + 16, y + 8, w - 32, 8, "#FFFFFF")
    counter.path(["M", x + 90, y, "Q", x + 90, y - 74, x + 170, y - 74, "Q", x + 250, y - 74, x + 250, y, "Z"], "#DDF3FFB0", "ink", 5).ellipse(x + 170, y - 80, 18, 18, "warn", "ink", 4)
    counter.path(["M", x + 112, y - 4, "Q", x + 170, y - 58, x + 228, y - 4, "Z"], "#D98A3D", "ink", 5)
    counter.path(["M", x + 560, y - 14, "Q", x + 600, y - 64, x + 640, y - 14, "Z"], "#F3C64B", "ink", 5).rect(x + 552, y - 14, 96, 12, "ink", None, 0, 5).ellipse(x + 600, y - 44, 13, 13, "ink")
    lamps = room.sheet("diner_lamps", z=7)
    for x in ((room.mx - 230, room.mx + room.mw + 230) if not room.tall else (200, 880)):
        lamps.glow(x, room.top + 230, 360, "#FFE9A3", 4, 0x1E)
        lamp(lamps, x, room.top, 150, "warn")
    near = room.sheet("diner_near", "foreground")
    y = room.bottom + 20
    x = room.left - 40
    near.path(["M", x, y, "L", x, y - 190, "Q", x + 4, y - 250, x + 42, y - 262, "L", x + 50, y - 330, "L", x + 76, y - 330, "L", x + 84, y - 262, "Q", x + 122, y - 250, x + 126, y - 190, "L", x + 126, y, "Z"], "#D1322E", "ink", 9).rect(x + 14, y - 170, 98, 80, "#F7EFDC", "ink", 5, 8)
    x = room.right - 80
    near.rect(x, y - 210, 150, 220, "#C9D1DA", "ink", 9, 12).rect(x + 18, y - 250, 116, 120, "#FFFFFF", "ink", 6, 4).rect(x + 14, y - 150, 124, 140, "#A9B4C0", "ink", 6, 8)


PLACES = {"loft": ("The studio with windows", loft), "server_room": ("Server room", server_room), "city_night": ("Roof over the city at night", city_night), "library": ("Library", library),
          "inside_computer": ("Inside a computer", inside_computer), "diner": ("Diner kitchen", diner)}


def text_of(scene):
    """As JSON, with one shape to a line."""
    parts = []
    for each in scene["objects"]:
        art = each.get("art")
        head = json.dumps({k: v for k, v in each.items() if k != "art"})
        parts.append("    " + (head if not art else head[:-1] + ', "art": [\n' + ",\n".join("      " + json.dumps(a) for a in art) + "\n    ]}"))
    rest = {k: v for k, v in scene.items() if k != "objects"}
    return json.dumps(rest)[:-1] + ',\n  "objects": [\n' + ",\n".join(parts) + "\n  ]\n}\n"


if __name__ == "__main__":
    for id, (title, draw) in PLACES.items():
        for tall in (False, True):
            room = Room(tall)
            draw(room)
            file = SCENES / f"{id}{'.portrait' if tall else ''}.json"
            file.write_text(text_of(room.json(id, title)), "utf-8", newline="\n")
            print(f"{file.name}: {sum(len(s.art) for s in room.sheets)} shapes on {len(room.sheets)} sheets")

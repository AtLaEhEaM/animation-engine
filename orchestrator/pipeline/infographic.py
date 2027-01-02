"""Draws an infographic: a title and two to four cards, each with a drawing, a name and a number. Code places everything.

Its visual is a "scene" whose props have the layout "steps" (arrows from card to card), "comparison" (two large cards side by
side) or "facts". If all the values count the same unit, each card has a bar that grows to its share.
"""
import re

from ..agents.illustrator import find_word
from ..pictures import props as kit
from ..pictures.shapes import INK, around, draw
from .scenery import Scenery
from .sound import of_scene

LAYOUTS = ("steps", "comparison", "facts")
CARDS = ("#2F6BFF", "#D83A7C", "#0E9F6E", "#E0701A")  # White and yellow words can be read on all of them.
EDGE = 30


def planned(chunk, seen, find=kit.find):
    """The visual for what the model or the plan wants to show. `seen` are the lines during which it is on the screen, and `find`
    gives the name of a drawing for some words, or its parts."""
    info = chunk["info"]
    things, drawings, words = [], {}, [(line, i) for line in seen for i in range(len(line["text"].split()))]
    for item in info["items"]:
        found, id = find(item["what"]) or kit.find(item["name"]), f"card_{len(things) + 1}"
        if found and not isinstance(found, str):
            drawings[id], found = found, "own"
        things.append({"id": id, **({"drawing": found} if found else {}), **{key: item[key] for key in ("name", "value", "says") if item[key]}})
    parts = [0] + [i for i in range(1, len(words)) if words[i][0] is not words[i - 1][0] or words[i - 1][0]["text"].split()[words[i - 1][1]][-1] in ".,;:!?"]
    beats, before = [], -1
    for number, thing in enumerate(things):  # Each comes when it is named, or when its turn is.
        turn = round(len(words) * 0.7 * number / len(things))
        named = [words.index((line, found)) for line, found in ((line, find_word(line, thing["name"])) for line in seen) if found is not None]
        named = next((place for place in named if number and before < place <= turn + len(words) // 3), None)
        if named is None and number:  # Not in the middle of what is said about the card before.
            named = min((i for i in parts if i > before and abs(i - turn) <= max(2, len(words) // 4)), key=lambda i: abs(i - turn), default=None)
        before = min(len(words) - 1, max(before + 1, turn if named is None else named))
        line, word = words[before]
        beats.append({"at": {"ref": line["id"], "edge": "start", "word": word}, "action": "appear", "params": {"thing": thing["id"]}})
    return {"id": "v_" + chunk["id"], "component": "scene", "surface": "main_monitor#screen", "props": {"layout": info["kind"], "title": info["title"], "things": things, **({"drawings": drawings} if drawings else {})}, "beats": beats}


def amounts(values):
    """The numbers if all values count the same unit, so that they may be compared as bars. Else None."""
    found = [re.fullmatch(r"\s*(\d[\d,]*(?:\.\d+)?)\s*(.*)", value or "") for value in values]
    if not all(found) or len({each[2].strip().lower() for each in found}) > 1:
        return None
    out = [float(each[1].replace(",", "")) for each in found]
    return out if len(set(out)) > 1 else None


class Infographic(Scenery):
    def __init__(self, compiler, id, stage, visual, beats, begin, until):
        props = visual["props"]
        super().__init__(compiler, id, stage, {**visual, "props": {**props, "things": []}}, beats, begin, until)
        self.cards, self.layout, self.title = props["things"], props["layout"], props.get("title", "")

    def build(self):
        self.stands = self.places()
        self.heading()
        shares = amounts([card.get("value") for card in self.cards]) if self.layout != "comparison" else None
        times = self.c.moments([beat for _, _, beat in self.beats])
        come = {beat["params"]["thing"]: (at, chunk, number) for (chunk, number, beat), at in zip(self.beats, times)}
        for number, card in enumerate(self.cards):
            begin, *origin = come.get(card["id"], (self.begin, None, 0))
            before = self.count
            self.card(number, card, begin, shares[number] / max(shares) if shares else None)
            if number and self.layout == "steps":
                self.arrow(number, begin)
            if number and self.layout == "comparison":
                self.versus(begin)
            self.c.happened.append((self.stage, of_scene(begin, "appear", card.get("drawing"), False, None)))
            for made in range(before + 1, self.count + 1):
                self.c.origin[f"{self.id}_m{made:03}"] = tuple(origin)
        # When all are there, one after another moves, so that the picture is never still.
        now, turn = max(at for at, *_ in come.values()) + 1300 if come else self.begin, 0
        while now < self.until - 600:
            self.clip(self.name(self.cards[turn % len(self.cards)]["id"]), "scale", now, 420, keys=[(0, [1, 1], "ease_out"), (0.4, [1.06, 1.06], "ease_in_out"), (1, [1, 1], "linear")])
            now, turn = now + 900, turn + 1

    def places(self):
        """Middle, width and height of each card. Above them is the title, and higher up the counter of the video; below are the captions."""
        count, (left, right, top, bottom) = len(self.cards), (60, 1020, 450, 1330) if self.tall else (110, 1810, 335, 835)
        across = self.layout == "comparison" or not self.tall
        gap = (70 if across else 46) if self.layout == "steps" else 34 if self.tall or self.layout != "comparison" else 60
        room = (right - left if across else bottom - top) - gap * (count - 1)
        size = min(room / count, 700 if across else 290)
        first = ((left + right) if across else (top + bottom)) / 2 - (size * count + gap * (count - 1)) / 2 + size / 2
        middles = [first + i * (size + gap) for i in range(count)]
        self.across, self.gap = across, gap
        if across:
            high = bottom - top if not self.tall else 700
            return [(x, (top + bottom) / 2, size, high) for x in middles]
        return [((left + right) / 2, y, right - left, size) for y in middles]

    def fitting(self, text, size, width):
        return min(size, width / max(0.1, self.c.width_of(text)))

    def write_on(self, name, text, at, size, color, **more):
        self.add(name, type="text", text=text, style="title", size=round(size), color=color, stroke=INK, stroke_width=round(size * 0.16), transform={"position": [round(v) for v in at]}, **more)

    def heading(self):
        if not self.title:
            return
        size = self.fitting(self.title.upper(), 92 if self.tall else 76, self.w * 0.84)
        self.write_on(self.name("title"), self.title.upper(), (self.w / 2, min(y - high / 2 for _, y, _, high in self.stands) - size * 0.75), size, "#FFD23F", stages=[self.stage], layer="foreground", z=5)
        self.element("words", self.name("title"), "title", self.c.width_of(self.title.upper()) * size, size)

    def pop(self, name, begin, there=False):
        """`there`: it is seen from the start and only jumps, because an empty picture tells nothing."""
        if not there:
            self.c.clip(f"{name}_hide", type="set", target=name, property="opacity", start_ms=0, value=0)
            self.clip(name, "opacity", max(begin, 1), value=1)
        self.clip(name, "scale", begin, 340, keys=[(0, [0.72, 0.72], "ease_out"), (0.65, [1.08, 1.08], "ease_in_out"), (1, [1, 1], "linear")])

    def card(self, number, card, begin, share):
        x, y, wide, high = self.stands[number]
        name = self.name(card["id"])
        self.add(name, type="group", stages=[self.stage], layer="characters_front", z=30 + number, transform={"position": [round(x), round(y)]})
        self.add(name + "_box", type="shape", shape="rect", parent=name, z=0, size=[round(wide), round(high)], corner_radius=40, fill=CARDS[number % len(CARDS)], stroke="#FFFFFF", stroke_width=8, transform={"position": [0, 0]})
        self.element("card", name, card["id"], wide, high)
        value, title, says = card.get("value"), card["name"], card.get("says")
        if self.across:
            icon, middle = ((wide - 2 * EDGE) * 0.88, high * 0.43), (0, -high * 0.5 + EDGE + high * 0.23)
            words, room, line = 0, wide - 2 * EDGE, high * 0.13
            rows = [(value, 110, "#FFD23F"), (title, 74, "#FFFFFF")] if value else [(title, 80, "#FFD23F"), *((each, 50, "#FFFFFF") for each in self.lines(says, room, 50))]
            top = -high / 2 + EDGE + high * 0.46 + line * 0.75
        else:
            side = high - 2 * EDGE if not share else high - 2 * EDGE - 26
            icon, middle = (side * 1.25, side), (-wide / 2 + EDGE + side * 0.625, -13 if share else 0)
            words, room = side * 1.25 / 2 + EDGE / 2, wide - side * 1.25 - 3 * EDGE
            rows = [(value, 110, "#FFD23F"), (title, 66, "#FFFFFF")] if value else [(title, 84, "#FFD23F"), *((each, 52, "#FFFFFF") for each in self.lines(says, room, 52)[:2])]
            line = min(high * 0.4, (high - 2 * EDGE) / len(rows))
            top = -line * (len(rows) - 1) / 2 - (13 if share else 0)
        self.drawing(name, card.get("drawing"), card["id"], number, icon, middle)
        for i, (row, size, color) in enumerate(rows):
            self.write_on(f"{name}_t{i}", row, (words, top + i * line), min(self.fitting(row, size, room), line * 0.86), color, parent=name, z=20)
        if share:
            length, level = wide - 2 * EDGE, high / 2 - 28
            self.add(name + "_track", type="shape", shape="rect", parent=name, z=5, size=[round(length), 26], corner_radius=13, fill="#00000055", transform={"position": [0, round(level)]})
            full = max(26, round(length * share))
            self.add(name + "_bar", type="shape", shape="rect", parent=name, z=6, size=[full, 26], corner_radius=13, fill="#FFD23F", transform={"position": [round(-length / 2 + full / 2), round(level)]})
            self.clip(name + "_bar", "size", begin + 200, 700, from_=[26, 26], to=[full, 26], easing="ease_out")
            self.clip(name + "_bar", "position", begin + 200, 700, from_=[round(-length / 2 + 13), round(level)], to=[round(-length / 2 + full / 2), round(level)], easing="ease_out")
        self.pop(name, begin, there=not number)

    def lines(self, says, room, size):
        """The words in up to three rows."""
        rows = []
        for word in (says or "").split():
            if rows and self.c.width_of(f"{rows[-1]} {word}") * size <= room:
                rows[-1] += " " + word
            else:
                rows.append(word)
        return rows[:3]

    def drawing(self, name, drawing, id, number, room, middle):
        """The drawing in its part of the card. Without one, the card has its number in a circle."""
        inner = name + "_in"
        self.add(inner, type="group", parent=name, z=10, transform={"position": [round(v) for v in middle]})
        if not drawing:
            size = min(room) * 0.72
            self.add(inner + "_disc", type="shape", shape="ellipse", parent=inner, z=0, size=[round(size), round(size)], fill="#FFFFFF", stroke=INK, stroke_width=6, transform={"position": [0, 0]})
            self.add(inner + "_n", type="text", text=str(number + 1), style="title", size=round(size * 0.62), parent=inner, z=1, color=INK, transform={"position": [0, 0]})
            return
        ready = kit.PROPS.get(drawing) or {"parts": self.props["drawings"][id]}
        left, top, right, bottom = around(ready["parts"])
        k = min(room[0] / (right - left), room[1] / (bottom - top))
        i = 0
        for place, part in enumerate(ready["parts"]):
            for shape in draw(part, k, ((left + right) / 2, (top + bottom) / 2), 5):
                self.add(f"{inner}_{i}", parent=inner, z=i, **shape)
                if place in ready.get("moves", {}):
                    self.run(f"{inner}_{i}", shape["transform"], ready["moves"][place], part.get("turn", 0), k)
                i += 1

    def arrow(self, number, begin):
        """From the card before to this one."""
        x, y, wide, high = self.stands[number]
        at = (x - wide / 2 - self.gap / 2, y) if self.across else (x, y - high / 2 - self.gap / 2)
        name, k = self.name(f"arrow_{number}"), self.gap / 70
        self.add(name, type="shape", shape="path", path="M -34 -16 L 4 -16 L 4 -38 L 44 0 L 4 38 L 4 16 L -34 16 Z", stages=[self.stage], layer="characters_front", z=50, fill="#FFD23F", stroke=INK, stroke_width=6,
                 transform={"position": [round(v) for v in at], "rotation": 0 if self.across else 90, "scale": [k, k]})
        self.c.clip(f"{name}_hide", type="set", target=name, property="opacity", start_ms=0, value=0)
        self.clip(name, "opacity", max(begin, 1), value=1)

    def versus(self, begin):
        name = self.name("versus")
        at = ((self.stands[0][0] + self.stands[1][0]) / 2, self.stands[0][1] + self.stands[0][3] * 0.44)
        self.add(name, type="group", stages=[self.stage], layer="characters_front", z=60, transform={"position": [round(v) for v in at]})
        self.add(name + "_disc", type="shape", shape="ellipse", parent=name, z=0, size=[130, 130], fill=INK, stroke="#FFFFFF", stroke_width=7, transform={"position": [0, 0]})
        self.add(name + "_text", type="text", text="VS", style="title", size=62, parent=name, z=1, color="#FFD23F", transform={"position": [0, 0]})
        self.pop(name, begin)

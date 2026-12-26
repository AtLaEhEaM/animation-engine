"""Plays the scenes of the storyboard: things and characters in a place, and what happens to them, as shapes and clips.

A scene is the visual "scene". Its props have a place, a time of day, the cast and the things; `drawings` has the parts
of the things that the model drew itself. Positions are given in words, and code finds the room.
"""
import math

from ..documents import read_json
from ..config import HOME
from ..pictures import places, props as kit
from ..pictures.shapes import INK, around, draw
from .sound import of_actor, of_scene

SPOTS = {"far_left": 0.13, "left": 0.31, "middle": 0.5, "right": 0.69, "far_right": 0.87}
LEVELS = ("ground", "air", "sky")
SIZES = {"small": 0.75, "medium": 1.15, "big": 1.65, "huge": 2.4}
OWN = 250  # The height of a thing that the model drew, at size "medium".
BODY = {"balthazar": (300, 560), "octopus": (330, 400)}  # How much room a character takes, at scale 1.
SCALE = {"balthazar": 0.96, "octopus": 1.12}
FLOATS = 270  # The middle of the octopus above the ground.
MOVES = ("jump", "shrug", "think", "wave", "gesture", "react")
COPIED = {"express", "set_mood", "gesture", "shrug", "think", "react", "jump", "wave", "check_watch"}  # What a character does in the studio, it also does in a scene.
ARMS = ("upper_arm", "forearm", "hand")
HOLD = {"right": (-50, -55)}  # Shoulder and elbow of the arm in front, in degrees.
TENTACLE = [[0, 0], [32, 4], [64, -2], [94, -18], [116, -42], [128, -72]]
DIRECTED = {"fish", "shark", "car", "truck", "shopping_cart", "camera"}
MOST_COPIES, MOST_SHAPES = 34, 420
VOWELS = {"a": "open", "e": "small", "i": "wide", "o": "round", "u": "round", "y": "wide"}
RISING = ("#FFFFFF", "#FFD23F", "#FF9F45", "#FF6B5D")
QUIET = 1900  # So long nothing may happen, in ms.
CONTAINERS = {"trash_can", "bucket", "box", "crate", "barrel", "chest", "sack", "safe", "shopping_cart", "machine"}  # What flies there is gone.
FIRST_SEEN = {"appear", "fall_in", "pile_up"}  # What they bring in is not there before.


class Thing:
    """Something in a scene, with its place in the world. `at` is its pivot: the foot of what stands, else the middle."""

    def __init__(self, given, drawing, scale, unit, sea=False):
        ready = kit.PROPS.get(given["drawing"])
        self.id, self.name, self.given = given["id"], given["drawing"], given
        self.parts = ready["parts"] if ready else drawing
        self.box = around(self.parts)
        self.rest = ready["rest"] if ready else "still"
        self.moves = ready["moves"] if ready else {}
        self.points = {key: ready[key] for key in ("grip", "tip", "deck")} if ready else dict.fromkeys(("grip", "tip", "deck"))
        self.level = given.get("level", "ground") if not (sea and self.rest == "swim") else "ground"
        self.high = (ready["size"] if ready else OWN) * SIZES[given.get("size", "medium")] * scale
        self.unit = unit
        self.side, self.at, self.parent, self.z = 1, (0, 0), None, 10
        self.now, self.scale, self.shown = (0, 0), 1.0, True
        self.buries = False
        self.copies, self.pile, self.spilled, self.close, self.base, self.edges = 0, None, 0, 1.0, 0, (0, 0)  # Of a pile.
        self.fit(1e9, 1e9)

    def fit(self, width, height):
        left, top, right, bottom = self.box
        self.high = min(self.high, height, width * (bottom - top) / (right - left))
        self.k = self.high / (bottom - top)
        self.wide = (right - left) * self.k
        self.pivot = ((left + right) / 2, bottom if self.level == "ground" else (top + bottom) / 2)

    def point(self, name):
        """A point of the drawing in the world, where the thing is now."""
        x, y = self.points.get(name) or ((self.box[0] + self.box[2]) / 2, (self.box[1] + self.box[3]) / 2)
        return self.now[0] + (x - self.pivot[0]) * self.k * self.scale * self.side, self.now[1] + (y - self.pivot[1]) * self.k * self.scale

    def middle(self):
        return self.now[0], self.now[1] - (self.high * self.scale / 2 if self.level == "ground" else 0)

    def top(self):
        return self.middle()[1] - self.high * self.scale / 2


class Scenery:
    LABEL = 58  # The size of names.
    CLOSEST = 1.35, 1.7  # How close the camera may come to a thing, vertical and wide.
    fades = True  # Whether an explosion clears away.

    def __init__(self, compiler, id, stage, visual, beats, begin, until):
        self.c, self.id, self.stage = compiler, id, stage
        self.props, self.beats, self.begin, self.until = visual["props"], beats, begin, until
        self.tall = compiler.board.get("format", "wide") == "vertical"
        self.w, self.h, self.ground = (1080, 1920, 1290) if self.tall else (1920, 1080, 870)
        held = {each.get("holds") for each in self.props.get("cast", [])}
        crowd = len(self.props.get("cast", [])) + sum(each.get("level", "ground") == "ground" and each["id"] not in held for each in self.props["things"])
        self.zoom = (1.25 if crowd <= 2 else 1.08) if self.tall else 1.0
        self.place = self.props.get("place", "stage")
        self.metered = any(line.get("gauge") for line in self.c.lines)
        self.low = self.h * (0.2 if self.metered else 0.15)  # Words stay below the clock and the counter.
        # A vertical picture has a lot of floor. The cast stands in front, and the things behind it, above the captions.
        self.front = self.ground + (0 if not self.tall else 90 if self.place == "ocean" else 250)
        self.busy, self.count = {}, 0
        self.words, self.held, self.mounts = [], {}, {}  # Big words: middle, half their width, size and when.
        drawings = self.props.get("drawings", {})
        self.things = {each["id"]: Thing(each, drawings.get(each["id"]), self.zoom, 1, self.place == "ocean") for each in self.props["things"]}
        self.cast = {each["who"]: dict(each) for each in self.props.get("cast", [])}

    # ---- Clips and objects ----

    def name(self, id):
        return f"{self.id}_{id}"

    def add(self, id, **fields):
        self.c.objects.append({"id": id, **fields})
        self.c.origin[id] = self.id

    def element(self, kind, id, of, wide, high, **more):
        """Remembers what is shown, so that it can be measured how busy the picture is."""
        self.c.elements.append({"id": id, "kind": kind, "of": of, "stage": self.stage, "wide": wide, "high": high, **more})

    def clip(self, target, property, begin, length=0, **fields):
        """A tween, keyframes or a set. Clips on one property of one object never overlap: a later one waits."""
        begin = max(0, round(begin))
        taken = self.busy.get((target, property), 0)
        begin = max(begin, taken)
        length = min(round(length), self.c.end - begin - 40)
        if begin >= self.c.end - 60:
            return
        self.count += 1
        id = f"{self.id}_m{self.count:03}"
        if "value" in fields or length < 40:
            value = fields["value"] if "value" in fields else fields.get("to", fields["keys"][-1][1] if "keys" in fields else None)
            self.c.clip(id, type="set", target=target, property=property, start_ms=begin, value=value)
            self.busy[target, property] = begin + 1
            return
        if "keys" in fields:
            rows = [{"offset_ms": round(share * length), "value": value, "easing": ease} for share, value, ease in fields["keys"]]
            rows[-1].pop("easing")
            self.c.clip(id, type="keyframes", target=target, property=property, start_ms=begin, keys=rows)
        else:
            self.c.clip(id, type="tween", target=target, property=property, start_ms=begin, duration_ms=length, to=fields["to"], easing=fields.get("easing", "ease_in_out"), **({"from": fields["from_"]} if "from_" in fields else {}))
        self.busy[target, property] = begin + length + 1

    def loop(self, target, property, values, step, begin=None, smooth=True):
        """Goes through the values again and again while the scene is in the video."""
        begin = max(0, self.begin if begin is None else begin)
        length = min(self.until, self.c.end - 60) - begin
        count = max(1, min(400, int(length // step)))
        if length < 200:
            return
        ease = "ease_in_out" if smooth else "linear"
        self.clip(target, property, begin, count * step, keys=[(i / count, values[i % len(values)], ease) for i in range(count + 1)])

    # ---- Building ----

    def build(self):
        self.background()
        self.arrange()
        for thing in self.things.values():
            self.put(thing)
        for who, each in self.cast.items():
            self.enter(who, each)
        self.play()
        self.close_looks()

    def close_looks(self):
        """A close look at something small keeps some of the scene in the picture, and never cuts through words."""
        seen = {self.name(id): (*thing.middle(), thing.wide * thing.scale, thing.high * thing.scale, self.CLOSEST[0 if self.tall else 1]) for id, thing in self.things.items()}
        for who, each in self.cast.items():
            wide, high = (v * SCALE[who] * self.zoom for v in BODY[who])
            seen[self.name(who)] = (each["x"], each["y"] - (high / 2 if who == "balthazar" else 0), wide, high, 9)
        for clip in self.c.clips:
            if clip.get("action") != "focus" or clip["params"]["at"] not in seen:
                continue
            center, level, wide, high, closest = seen[clip["params"]["at"]]
            margin = max(170, (1080 / closest - (wide if self.tall else high)) / 2)
            labels = [(each.now[0], self.c.width_of(each.given["label"]) * self.LABEL / 2) for each in self.things.values() if each.id in self.labelled and each.shown and each.name != "sign"]
            people = [(each["x"], BODY[who][0] * SCALE[who] * self.zoom * 0.36) for who, each in self.cast.items() if self.name(who) != clip["params"]["at"]]  # Nobody is cut in half.
            for x, half in sorted([(x, half) for x, _, half, _, begin in self.words if begin < clip["start_ms"] + 1500] + labels + people, key=lambda each: abs(each[0] - center)):
                view = self.w * max(1 / 8, min(1, max((wide + 2 * margin) / self.w, (high + 2 * margin) / self.h))) / 2
                middle = max(view, min(self.w - view, center))
                if abs(x - middle) - half < view < (abs(x - middle) + half) / 0.86:
                    margin = max(margin, (abs(x - center) + half) / 0.86 - wide / 2)
            middle = level
            for x, y, half, size, begin in self.words:
                view = max(self.h / 8, min(self.h, high + 2 * margin)) / 2
                if begin < clip["start_ms"] + 1500 and abs(x - center) < half + self.w * 0.2 and 0 < middle - y < view + size and (abs(middle - y) + size) / 0.86 > view:
                    margin = max(margin, (middle - y + size) / 0.86 - high / 2)
            clip["params"]["margin"] = round(min(1000, margin))

    def background(self):
        seed = sum(map(ord, self.id + self.place))
        behind, before = places.behind(self.place, self.w, self.h, self.ground, self.props.get("time", "day"), self.c.look, seed)
        for number, layer in enumerate(behind + before):
            group = self.name(f"bg_{number}")
            near = number >= len(behind)
            self.add(group, type="group", stages=[self.stage], layer="characters_front" if near else "background", z=40 + number if near else 10 + number, transform={"position": [0, 0]})
            for i, shape in enumerate(layer["shapes"]):
                self.add(f"{group}_{i}", parent=group, z=i, **shape)
            sway, rise, period = layer["sway"], layer["rise"], layer["period"]
            if layer["on"]:
                length = min(self.until, self.c.end - 60) - self.begin
                self.clip(group, "position", self.begin, length, from_=[0, 0], to=[round(layer["on"] * length / 6000), 0], easing="linear")
            elif sway or rise:
                self.loop(group, "position", [[0, 0], [sway, rise]] if number % 2 else [[sway, rise], [0, 0]], period // 2)

    def arrange(self):
        """Gives everything its place. The cast comes first; things that would cover something move aside or get smaller."""
        taken = []
        held = self.held = {each["holds"]: who for who, each in self.cast.items() if each.get("holds")}
        if self.place == "ocean" and "balthazar" in self.cast and not self.cast["balthazar"].get("on"):  # Nobody stands on water.
            if "boat" not in self.things:
                self.things["boat"] = Thing({"id": "boat", "drawing": "boat", "spot": self.cast["balthazar"]["spot"], "level": "ground", "size": "medium"}, None, self.zoom, 1)
            self.cast["balthazar"]["on"] = "boat"
        self.mounts = riders = {each["on"]: who for who, each in self.cast.items() if each.get("on")}
        for who, each in self.cast.items():
            if not each.get("on"):
                width, height = (v * SCALE[who] * self.zoom for v in BODY[who])
                x = self.free(taken, SPOTS[each["spot"]] * self.w, self.front - height / 2 - (60 if who == "octopus" else 0), width * 0.8, height)
                each["x"] = x
        if sum(each.get("on") is not None for each in self.cast.values()) == 2 and len(riders) == 1:  # Room for two.
            mount = self.things[next(iter(riders))]
            mount.high *= max(1, self.w * (0.5 if self.tall else 0.36) / mount.wide)
        for id, who in riders.items():  # And for the head of who stands on it.
            mount = self.things[id]
            deck = mount.points["deck"]
            share = (mount.box[3] - deck[1]) / (mount.box[3] - mount.box[1]) if deck else 1
            mount.high = min(mount.high, max(120, (self.front - self.h * (0.17 if self.metered else 0.1) - BODY[who][1] * SCALE[who] * self.zoom) / max(0.2, share)))
        piles = {beat["params"].get("thing") for _, _, beat in self.beats if beat["action"] == "pile_up"}
        flying = {beat["params"].get("thing") for _, _, beat in self.beats if beat["action"] == "fly_to"}
        order = sorted(self.things.values(), key=lambda thing: (thing.id not in riders, -thing.high))  # The large ones find it hardest.
        for thing in order:
            if thing.id in held:
                continue
            # Close to the camera, a thing may be as large as a person. More would hide the rest.
            thing.fit(self.w * (0.62 if thing.given.get("size") == "huge" else 0.56 if self.tall else 0.44), (self.ground - 110) * (0.95 if thing.given.get("size") == "huge" else 0.7))
            sinks = 130 if self.place == "ocean" and thing.name in ("boat", "ship") else -40 if self.place == "ocean" and thing.rest == "swim" else 0
            x = SPOTS[thing.given["spot"]] * self.w
            floor = (self.front if thing.id in riders else self.ground + (30 if self.tall else 0)) + sinks
            y = {"ground": floor - thing.high / 2, "air": self.ground * 0.5, "sky": self.ground * 0.24}[thing.level]
            y = max(y, thing.high / 2 + (self.h * 0.17 if self.metered else 60))  # Under the clock and the counter.
            if thing.id in piles:
                thing.fit(self.w * (0.2 if self.tall else 0.16), self.h * 0.16)
                y = floor - thing.high / 2 if thing.level == "ground" else y
            written = len(thing.given.get("label") or "") * 34 / thing.wide if thing.name != "sign" else 0
            aside = max(1, written, 3.2 if thing.id in piles else 0)  # A pile is wider than what it is made of, and so may a label be.
            for _ in range(4):
                room = [box for box in taken if thing.id not in riders or box[4] != "cast"]
                moved = self.free(room, x, y, thing.wide * aside, thing.high, keep=False)
                if moved is None and self.tall and thing.level == "ground" and thing.rest != "swim" and thing.id not in riders and thing.id not in piles:  # There is always room higher up.
                    up = self.h * 0.36
                    moved = self.free(room, x, up, thing.wide * aside, thing.high, keep=False)
                    if moved is not None:
                        thing.level, y = "air", up
                        thing.fit(thing.wide, thing.high)
                if moved is not None:
                    break
                thing.fit(thing.wide * 0.82, thing.high * 0.82)
                y = floor - thing.high / 2 if thing.level == "ground" else y
            x = moved if moved is not None else self.inside(x, thing.wide)
            taken.append((x, y, thing.wide * aside, thing.high, "thing"))
            if thing.id in riders:  # And who stands on it.
                width, height = (v * SCALE[riders[thing.id]] * self.zoom for v in BODY[riders[thing.id]])
                pair = sum(each.get("on") == thing.id for each in self.cast.values()) == 2
                taken.append((x, y - height / 2, thing.wide if pair else width * 0.8, height, "cast"))
            thing.at = thing.now = (round(x), round(y + thing.high / 2 if thing.level == "ground" else y))
            thing.side = -1 if thing.name in DIRECTED and x > self.w / 2 else 1
            thing.z = 5 if thing.given.get("size") == "huge" and thing.id not in riders else 50 if thing.rest == "swim" else (52 if self.tall else 22) if thing.id in riders else 42 if thing.id in piles else 44 if thing.id in flying else 30
        both = len(self.cast) == 2 and len({each.get("on") for each in self.cast.values()}) == 1
        for who, each in self.cast.items():
            if each.get("on"):
                thing = self.things[each["on"]]
                spot = thing.point("deck") if thing.points["deck"] else (thing.now[0], thing.top())
                aside = 0
                if both:  # Side by side.
                    first = min(self.cast, key=lambda name: (SPOTS[self.cast[name]["spot"]], name))
                    aside = thing.wide * 0.27 * (-1 if who == first else 1)
                each["x"], each["y"], each["parent"] = spot[0] + aside, spot[1], thing
            else:
                each["y"] = self.front + 10
            each["side"] = {"left": -1, "right": 1}.get(each.get("looks")) or (1 if each["x"] <= self.w / 2 else -1)
            if who == "octopus":
                each["y"] -= FLOATS * self.zoom
        for id, who in held.items():
            self.hand_over(self.things[id], who)
        # A few names say more than many: not on what is held or stood on, none twice, and three at most.
        self.labelled, names = set(), set()
        acts = [beat["params"].get("thing") for _, _, beat in self.beats]
        for thing in sorted(self.things.values(), key=lambda thing: -acts.count(thing.id)):
            name = thing.given.get("label")
            if name and thing.id not in held and thing.id not in riders and name.lower() not in names and len(names) < 3 or thing.name == "sign":
                self.labelled.add(thing.id)
                names.add((name or "").lower())

    def inside(self, x, width):
        half = min(width / 2, self.w * 0.45)
        return max(half + self.w * 0.03, min(self.w * 0.97 - half, x))

    def free(self, taken, x, y, width, height, keep=True):
        """The nearest place to x where little is covered, or None. With `keep` it is always taken."""
        def covered(at):
            worst = 0
            for ox, oy, ow, oh, _ in taken:
                across = min(at + width / 2, ox + ow / 2) - max(at - width / 2, ox - ow / 2)
                down = min(y + height / 2, oy + oh / 2) - max(y - height / 2, oy - oh / 2)
                if across > 0 and down > 0:
                    worst = max(worst, across * down / min(width * height, ow * oh))
            return worst
        tries = [self.inside(x + side * step * self.w * 0.03, width) for step in range(26 if keep else 15) for side in (1, -1)]  # What stands on the left does not end up on the right.
        found = next((at for at in tries if covered(at) < 0.14), None)
        if keep:
            found = found if found is not None else self.inside(x, width)
            taken.append((found, y, width, height, "cast"))
        return found

    def hand(self, who):
        """Where the hand is that holds something."""
        each, s = self.cast[who], SCALE[who] * self.zoom
        if who == "balthazar":
            a, b = (math.radians(v) for v in HOLD["right"])
            x, y = -50 - 96 * math.sin(a) - 112 * math.sin(a + b), -425 + 96 * math.cos(a) + 112 * math.cos(a + b)
        else:
            x, y = 76.4 + TENTACLE[-1][0], 54 + TENTACLE[-1][1]
        return each["x"] + x * s * each["side"], each["y"] + y * s

    def hand_over(self, thing, who):
        each = self.cast[who]
        thing.level = "air"
        if thing.points["tip"] is None and len({each.get("on") for each in self.cast.values()}) == 1 and len(self.cast) == 2 and each.get("on"):  # They stand close together, and it must not hide a face.
            thing.high *= 0.6
        thing.fit(self.w * (0.34 if self.tall and len(self.cast) > 1 else 0.5), 640 * self.zoom if thing.points["tip"] else 420 * self.zoom)
        grip = thing.points["grip"] or ((thing.box[0] + thing.box[2]) / 2, thing.box[1] + (thing.box[3] - thing.box[1]) * 0.6)
        behind = grip[0] > thing.pivot[0] + (thing.box[2] - thing.box[0]) * 0.2  # Then it is turned round, so that it points away from the body.
        thing.side, thing.rest, thing.parent, thing.z = each["side"] * (-1 if behind else 1), "still", each.get("parent"), (34 if who == "octopus" else 24) + self.nearer(who)
        x, y = self.hand(who)
        thing.at = thing.now = (round(x - (grip[0] - thing.pivot[0]) * thing.k * thing.side), round(y - (grip[1] - thing.pivot[1]) * thing.k))
        thing.held = who

    def nearer(self, who):
        """What is added to the z of the cast, so that it is in front of the things in a vertical picture."""
        return 30 if self.tall and not self.cast[who].get("parent") else 0

    def home(self, thing_or_none, z):
        """Fields that say to what an object belongs."""
        if thing_or_none is not None:
            return {"parent": self.name(thing_or_none.id) + "_in", "z": z - 60}
        return {"stages": [self.stage], "layer": "characters_front", "z": z}

    def local(self, parent, point):
        return [round(point[0] - (parent.at[0] if parent else 0)), round(point[1] - (parent.at[1] if parent else 0))]

    def put(self, thing, id=None, at=None, k=1.0, z=None):
        """Draws a thing: an outer group that is moved by what happens, and an inner one that is never quite still."""
        name = self.name(id or thing.id)
        self.add(name, type="group", **self.home(thing.parent, z or thing.z), transform={"position": self.local(thing.parent, at or thing.at)})
        self.add(name + "_in", type="group", parent=name, z=0, transform={"position": [0, 0], "scale": [thing.side, 1]})
        if not getattr(thing, "held", None):
            self.element("thing", name, thing.id, thing.wide * k, thing.high * k, lift=-thing.high * k / 2 if thing.level == "ground" else 0, behind=(z or thing.z) < 26)
        number = 0
        for place, part in enumerate(thing.parts):
            for shape in draw(part, thing.k * k, thing.pivot, 6 if thing.high * k > 120 else 4.5):
                self.add(f"{name}_{number}", parent=name + "_in", z=number, **shape)
                if place in thing.moves and not id:
                    self.run(f"{name}_{number}", shape["transform"], thing.moves[place], part.get("turn", 0), thing.k * k)
                number += 1
        if id:
            return name
        rest = {"bob": ("position", [[0, 0], [0, -16]], 850), "rock": ("rotation", [-2.5, 2.5], 1100), "swim": ("position", [[-22, 0], [0, -10], [22, 0], [0, 10]], 520), "shiver": ("rotation", [-1.6, 1.6], 110),
                "flicker": ("scale", [[thing.side, 1], [thing.side * 0.94, 1.08], [thing.side * 1.03, 0.97]], 130), "turn": ("rotation", [0, 180, 360], 2600)}.get(thing.rest)
        if not rest and thing.level != "ground" and not getattr(thing, "held", None):
            rest = ("position", [[0, 0], [0, -12]], 1000)
        if rest:
            if thing.rest == "turn":  # On and on, instead of back.
                length = min(self.until, self.c.end - 60) - max(0, self.begin)
                self.clip(name + "_in", "rotation", max(0, self.begin), length, from_=0, to=round(length * 0.07), easing="linear")
            else:
                self.loop(name + "_in", rest[0], rest[1], rest[2])
        if thing.given.get("label") and thing.id in self.labelled:
            self.label(thing, thing.given["label"])
        return name

    def run(self, name, at, move, turn, k):
        """A part that moves by itself: "spin" turns, and "pump" goes up and down along its own direction."""
        kind, much, phase = move
        begin = max(0, self.begin)
        if kind == "spin":
            length = min(self.until, self.c.end - 60) - begin
            start = at.get("rotation", 0)
            self.clip(name, "rotation", begin, length, from_=start, to=round(start + much * length * 0.24), easing="linear")
            return
        (x, y), angle = at["position"], math.radians(turn)
        ends = [[round(x + side * much * k * math.sin(angle), 1), round(y - side * much * k * math.cos(angle), 1)] for side in (1, -1)]
        self.loop(name, "position", ends[::-1] if phase else ends, 260)

    def safe(self, name, x, half):
        """Keeps words away from the edge, also while the camera moves. Those that the engine still complains about go further in."""
        x = max(self.w * 0.085 + half, min(self.w * 0.915 - half, x))
        return x + (self.w / 2 - x) * (1 - self.c.scales.get(name, 1.0))

    def label(self, thing, text, own=None, color=None):
        """Words on a sign, under what floats and over what stands. They stay in the picture and do not turn."""
        name = self.name(own or thing.id + "_label")
        board = thing.name == "sign"
        size = min(self.LABEL * (0.86 if self.tall else 1), self.w * 0.8 / self.c.width_of(text))
        half = self.c.width_of(text) * size / 2 + 16
        if board:
            size = min(size, thing.wide * 0.86 / self.c.width_of(text))
        if self.c.scales.get(name) == 0:  # It never fitted into the picture.
            return name
        x = self.safe(name, thing.at[0], half)
        y = -thing.k * (thing.pivot[1] - 32) if board else (-thing.high - size * 0.7 if thing.level == "ground" else thing.high / 2 + size * 0.75)
        if thing.at[1] + y < self.h * 0.085 + size * 0.6:
            y = self.h * 0.085 + size * 0.6 - thing.at[1]
        ink = {"color": INK} if board else {"color": color or "#FFFFFF", "stroke": INK, "stroke_width": round(size * 0.24)}
        self.add(name, type="text", text=text, style="title", size=round(size), parent=self.name(thing.id), z=90, transform={"position": [round(x - thing.at[0]), round(y)]}, **ink)
        self.element("words", name, thing.id, half * 2 - 32, size)
        return name

    # ---- The cast ----

    def enter(self, who, each):
        name = self.name(who)
        each["name"], s = name, round(SCALE[who] * self.zoom, 3)
        each["parent"] = each.get("parent")
        position = self.local(each["parent"], (each["x"], each["y"]))
        self.add(name, type="character", character=who, **self.home(each["parent"], (32 if who == "octopus" else 26) + self.nearer(who)), facing="right" if each["side"] > 0 else "left", expression=each.get("face", "neutral"),
                 **({"mood": "purple"} if who == "octopus" else {}), transform={"position": position, "scale": [s, s]})
        for kind, wide, high, lift in (("character", *BODY[who], -BODY[who][1] / 2 if who == "balthazar" else 0), ("face", 190 if who == "balthazar" else 220, 230, -445 if who == "balthazar" else -85)):
            self.element(kind, name, who, wide, high, lift=lift)
        arms = []
        if each.get("holds"):
            if who == "balthazar":
                arms = [f"{part}_right" for part in ARMS]
                for part, angle in zip(arms, (*HOLD["right"], 0)):
                    self.clip(f"{name}#{part}", "rotation", 0, value=angle)
            else:
                self.clip(name, "tentacle_8.points", 0, value=TENTACLE)
        self.copy(who, name, bool(arms) or bool(each.get("holds")), arms)
        self.speak(who, name)

    def copy(self, who, name, holds, arms):
        """What the character does in the studio at this time, as far as it makes sense here."""
        begin, until = self.begin, self.until
        for clip in [clip for clip in self.c.clips if clip.get("target", "").partition("#")[0] == who]:
            start = clip["start_ms"] if "start_ms" in clip else self.c.time(clip["start_ref"])
            if not begin - 300 <= start < until:
                continue
            part = clip["target"].partition("#")[2]
            if clip["type"] == "action":
                if clip["action"] not in COPIED or holds and clip["action"] not in ("express", "set_mood"):
                    continue
            elif clip.get("property") in ("visible", "position", "scale", "opacity", "facing") or not part or part in arms or holds:
                continue
            self.c.clip(f"{clip['id']}_{self.id}", **{k: v for k, v in clip.items() if k not in ("id", "target")}, target=name + (f"#{part}" if part else ""))

    def speak(self, who, name):
        """The mouth of the double. The engine moves only the mouth of the one who owns the line."""
        mouths = {each["id"]: each["mouth_shape"] for each in rig(who)["expressions"]}
        for line in self.c.lines:
            start = self.c.starts[line["id"]]
            if line["speaker"] != who or start >= self.until or start + self.c.lengths[line["id"]] <= self.begin:
                continue
            last = None
            words = self.c.words[line["id"]]
            for i, word in enumerate(words):
                sounds = [VOWELS[letter] for letter in word["text"].lower() if letter in VOWELS] or ["small"]
                sounds = [each for j, each in enumerate(sounds) if not j or each != sounds[j - 1]][:4]
                step = max(70, (word["end_ms"] - word["start_ms"]) / (len(sounds) * 2))
                for j, shape in enumerate(sounds):
                    for part, mouth in enumerate((shape, "closed" if word["text"][-1] in ".,!?" and j == len(sounds) - 1 else "small")):
                        at = start + word["start_ms"] + (j * 2 + part) * step
                        if mouth != last:
                            self.clip(name, "mouth.shape", at, value=mouth)
                            last = mouth
            self.clip(name, "mouth.shape", start + words[-1]["end_ms"] + 40, value=mouths.get(line["expression"], "closed"))

    # ---- What happens ----

    def play(self):
        beats = [beat for _, _, beat in self.beats]
        times = self.c.moments(beats)
        first = {}
        for beat in beats:
            first.setdefault(beat.get("params", {}).get("thing"), beat["action"])
        self.coming = {id for id, action in first.items() if action in FIRST_SEEN}  # Not there yet.
        for (chunk, number, beat), begin, following in zip(self.beats, times, [*times[1:], self.until]):
            before = self.count
            params = beat.get("params", {})
            thing = self.things.get(params.get("thing"))
            if beat["action"] == "act":
                self.act(params, begin)
                self.c.happened.append((self.stage, of_actor(begin, params.get("how"))))
            elif thing:
                landed = getattr(self, "do_" + beat["action"])(thing, params, begin)
                self.c.happened.append((self.stage, of_scene(begin, beat["action"], thing.name, thing.high * thing.scale > 260, landed)))
            for made in range(before + 1, self.count + 1):
                self.c.origin[f"{self.id}_m{made:03}"] = (chunk, number)
            for i in range(1, int((following - begin - 600) // QUIET) + 1):
                self.stir(thing, begin + i * QUIET)
        for id, action in first.items():
            if id in self.things and action in FIRST_SEEN:
                self.c.clip(f"{self.name(id)}_hide", type="set", target=self.name(id), property="opacity", start_ms=0, value=0)

    def stir(self, last, begin):
        """Something small happens when nothing else does: a pile goes on growing, or a thing bounces."""
        pile = next((each for each in self.things.values() if each.pile is not None and each.shown and each.copies < MOST_COPIES * 2), None)
        if pile and pile.spilled < 5:
            return self.spill(pile, begin)
        there = [each for each in self.things.values() if each.shown and each.id not in self.held and not each.parent and each.id not in self.coming]
        if there:
            thing = last if last in there and self.count % 2 else there[self.count % len(there)]
            k = thing.scale
            self.clip(self.name(thing.id), "scale", begin, 420, keys=[(0, [k, k], "ease_out"), (0.3, [round(k * 1.1, 2), round(k * 0.88, 2)], "ease_out"), (0.65, [round(k * 0.95, 2), round(k * 1.1, 2)], "ease_in_out"), (1, [k, k], "linear")])

    def spill(self, thing, begin):
        """Three more fall beside the pile."""
        thing.spilled += 1
        first, last = thing.edges
        for i in range(3):
            side = 1 if (i + thing.spilled) % 2 else -1
            out = (thing.spilled + 1) // 2
            x = (last if side > 0 else first) + side * out * thing.wide * thing.close * (0.7 if i < 2 else 0.2)
            y = thing.base - (thing.high * thing.close * 0.9 if i == 2 else 0)
            self.drop(thing, (max(thing.wide / 2, min(self.w - thing.wide / 2, x)), y), begin + i * 150, thing.close, 66 if thing.buries else None)

    def drop(self, thing, at, begin, k, z=None):
        thing.copies += 1
        i, (x, y) = thing.copies, at
        name = self.put(thing, f"{thing.id}_c{i}", at=(round(x), round(y)), k=k, z=z)
        self.c.clip(f"{name}_hide", type="set", target=name, property="opacity", start_ms=0, value=0)
        self.clip(name, "opacity", max(begin, 1), value=1)
        to = self.local(thing.parent, (x, y))
        self.clip(name, "position", begin, 330, from_=[to[0], to[1] - round(y + 200)], to=to, easing="ease_in")
        self.clip(name, "rotation", begin + 330, 160, keys=[(0, (-1) ** i * 7, "ease_out"), (1, (-1) ** i * (i % 3), "linear")])

    def show(self, thing, begin):
        self.coming.discard(thing.id)

        if not thing.shown or not self.busy.get((self.name(thing.id), "opacity")):
            self.clip(self.name(thing.id), "opacity", max(begin, 1), value=1)
        thing.shown = True

    def bump(self, begin, strength=16):
        self.c.shake(f"{self.id}_bump_{self.count}", self.stage, begin, strength)

    def do_appear(self, thing, params, begin):
        self.show(thing, begin)
        self.clip(self.name(thing.id), "scale", begin, 320, keys=[(0, [0.45, 0.45], "ease_out"), (0.65, [1.14, 1.14], "ease_in_out"), (1, [1, 1], "linear")])

    def do_fall_in(self, thing, params, begin):  # These three return when what they move lands.
        name, (x, y) = self.name(thing.id), self.local(thing.parent, thing.at)
        self.show(thing, begin)
        self.clip(name, "position", begin, 420, from_=[x, y - round(thing.at[1] + thing.high)], to=[x, y], easing="ease_in")
        self.clip(name, "scale", begin + 420, 280, keys=[(0, [1, 1], "ease_out"), (0.4, [1.16, 0.8], "ease_out"), (1, [1, 1], "linear")])
        self.bump(begin + 420, 18 if thing.high > 200 else 9)
        return [begin + 420]

    def do_pile_up(self, thing, params, begin):
        """One after another falls on the pile, or on the one that is there already. A number says how many there really are."""
        before = thing.pile
        count = max(2, int(params.get("count", self.props.get("count", 12))))
        rank = self.rank(count)
        shapes = sum(len(draw(part, thing.k, thing.pivot)) for part in thing.parts)
        shown = max(3, min(count, round(7 + (MOST_COPIES - 7) * rank), MOST_SHAPES // shapes)) - 1
        k = 1.0 if shown < 4 else 0.8 if shown < 9 else 0.66
        k = max(k, self.w * (0.11 if self.tall else 0.05) / thing.wide)  # Each can still be seen.
        buries = rank > 0.99 and thing.level == "ground" and not thing.parent and before is None and thing.id not in self.mounts
        if buries:  # The worst one lies in front of everybody, up to their necks.
            k = max(k, self.w * (0.135 if self.tall else 0.075) / thing.wide)
        wide, high = thing.wide * k * 0.96, thing.high * k * 0.92
        base = thing.at[1] - (0 if thing.level == "ground" else thing.high / 2 * (k - 1))
        if buries and self.tall:
            base = self.front + 20
        if before is not None:
            shown = max(3, shown * 2 // 3)
            base = before + high if before > high * 1.5 + 60 else base
        self.show(thing, begin)
        if thing.scale != 1:  # The first one is no giant among the others.
            thing.scale = 1.0
            self.clip(self.name(thing.id), "scale", begin, 200, to=[1, 1])
        x0, spaces, row = thing.at[0], [], 0
        across = max(2, min(math.ceil((math.sqrt(8 * shown + 1) - 1) / 2) + 1 + round(3 * rank), int(self.w * (0.55 + 0.4 * rank) / wide)))
        if across * wide > self.w * 0.5:  # A large pile fills the picture instead of leaning on its edge.
            x0 += (self.w / 2 - x0) * rank
        while len(spaces) < shown * (3 if buries else 1):
            here = max(1, across - row) if across - row > 0 else across
            for i in range(here):
                x = x0 + (i - (here - 1) / 2) * wide + (row % 2) * 6 + (0 if before is None else wide * 0.45)
                spaces.append((max(wide / 2 + 20, min(self.w - wide / 2 - 20, x)), base - row * high))
            row += 1
        faces = self.faces() if buries or not self.tall else []  # Else the cast stands in front of the pile.
        shown_face = lambda x, y: not any(abs(x - fx) < half + wide / 2 and y - high < bottom and y > top for fx, top, bottom, half in faces)
        stay = []
        for x, y in spaces:  # Each one lies on others, below the big number.
            if len(stay) < shown and y - high > (self.h * 0.27 if buries else 40) and shown_face(x, y) and (y == base or any(abs(x - ox) < wide * 0.8 and 0 < oy - y < high * 1.5 for ox, oy in stay)):
                stay.append((x, y))
        stay = stay or spaces[:shown]
        step = min(110, 1500 / len(stay))
        for i, at in enumerate(stay):
            self.drop(thing, at, begin + 60 + i * step, k, 66 if buries else None)
        self.bump(begin + 60 + len(stay) * step + 300, 20)
        thing.buries = buries
        thing.close, thing.base, thing.edges = k, base if before is None else thing.base, (min(x for x, _ in stay), max(x for x, _ in stay))
        thing.pile = min([y - high for _, y in stay] + ([before] if before is not None else []))
        if count > 3 and "count" in params:
            if thing.id in self.labelled and thing.name != "sign":  # The number takes the place of the name, which would be in the middle of the pile.
                self.clip(self.name(thing.id + "_label"), "opacity", begin, 200, to=0)
                self.labelled.discard(thing.id)
            name = self.write(thing, f"\u00d7 {count:,}", begin + min(900, len(stay) * step), "#FFD23F", thing.pile)
            # When the counter goes on, the old number would contradict it.
            later = [self.c.starts[line["id"]] for line in self.c.lines if line.get("gauge") and line["gauge"].get("count") != count and self.c.starts[line["id"]] > begin]
            if later and name:
                self.c.clip(f"{name}_old", type="set", target=name, property="visible", start_ms=min(later), value=False)
        return [begin + 60 + i * step + 330 for i in range(len(stay))]

    def rank(self, count):
        """How large a pile of so many looks, from 0 to 1: the last count of the video buries everything, and the first is still harmless."""
        counts = sorted({line["gauge"].get("count", 0) for line in self.c.lines if line.get("gauge")})
        if len(counts) > 1 and count >= counts[0]:
            return sum(each <= count for each in counts[1:]) / (len(counts) - 1)
        return min(1, math.log10(max(1, count)) / 6)

    def write(self, thing, text, begin, color="#FFD23F", top=None):
        """Big words over a thing, which jump in."""
        self.count += 1
        size = min(96, self.w * 0.84 / self.c.width_of(text)) * (0.9 if self.tall else 1)
        half = self.c.width_of(text) * size / 2 + 14
        name = f"{self.name(thing.id)}_w{self.count}"
        if self.c.scales.get(name) == 0:  # It never fitted into the picture.
            return
        x = self.safe(name, thing.now[0], half)
        over = thing.top() if top is None else top
        if top is not None:  # Over what stands around the pile, too, or the words and the thing would hide each other.
            over = min([over] + [each.top() for each in self.things.values() if each is not thing and each.shown and each.id not in self.held and each.id not in self.mounts and abs(each.now[0] - x) < half * 0.7 + each.wide * each.scale / 2 and each.middle()[1] + each.high * each.scale / 2 > top and each.top() > self.h * 0.3])
        y = max(self.low + size * 0.7, over - size * (1.35 if thing.id in self.labelled else 0.65))
        x, y = self.beside(name, x, y, half, size, begin, thing)
        self.words.append((x, y, half, size, begin))
        self.add(name, type="text", text=text, style="title", size=round(size), stages=[self.stage], layer="foreground", z=5, color=color, stroke=INK, stroke_width=round(size * 0.2), transform={"position": [round(x), round(y)], "rotation": -4})
        self.element("words", name, thing.id, half * 2 - 28, size)
        self.c.clip(f"{name}_hide", type="set", target=name, property="opacity", start_ms=0, value=0)
        self.clip(name, "opacity", max(begin, 1), value=1)
        self.clip(name, "scale", begin, 260, keys=[(0, [0.6, 0.6], "ease_out"), (0.6, [1.15, 1.15], "ease_in_out"), (1, [1, 1], "linear")])
        following = getattr(self, "written", {}).get(thing.id)
        if following:  # One word at a time over each thing.
            self.clip(following, "opacity", begin, value=0)
        self.written = {**getattr(self, "written", {}), thing.id: name}
        return name

    def faces(self):
        """Where the faces are: middle, top, bottom and half the width."""
        out = []
        for who, each in self.cast.items():
            s = SCALE[who] * self.zoom
            if each.get("parent") is None or each["parent"].shown:
                feet = [each["y"]] + ([self.front + 10 - (FLOATS * self.zoom if who == "octopus" else 0)] if each.get("parent") else [])  # Also where he is after a fall.
                out += [(each["x"], y - 560 * s, y - 330 * s, 95 * s) if who == "balthazar" else (each["x"], y - 215 * s, y + 45 * s, 110 * s) for y in feet]
        return out

    def beside(self, name, x, y, half, size, begin, thing):
        """The nearest place where big words cover no name of a thing and no face."""
        names = []
        for each in self.things.values():
            if each.id in self.labelled and each.shown and each.id not in self.coming and each is not thing:
                there = each.top() - 40 if each.level == "ground" else each.middle()[1] + each.high * each.scale / 2 + 43
                names.append((each.now[0], each.middle()[1] if each.name == "sign" else there, each.wide / 2 if each.name == "sign" else self.c.width_of(each.given["label"]) * self.LABEL / 2 + 16, each.high / 2 if each.name == "sign" else 32))
        clear = lambda x, y: all(abs(x - nx) > half + wide or abs(y - ny) > size * 0.62 + high for nx, ny, wide, high in names)
        names += [(x, (top + bottom) / 2, wide * 0.8, (bottom - top) / 2) for x, top, bottom, wide in self.faces()]
        for dx, dy in sorted(((dx, dy) for dx in range(-8, 9) for dy in range(-10, 5)), key=lambda to: math.hypot(to[0] * self.w * 0.05, to[1] * size * 0.5)):
            to = self.safe(name, x + dx * self.w * 0.05, half), y + dy * size * 0.5
            if self.low + size * 0.7 <= to[1] <= self.ground and clear(*to):
                return to
        return x, y

    def do_write(self, thing, params, begin):
        self.write(thing, params["text"], begin, top=thing.pile)

    def do_fly_to(self, thing, params, begin):
        to = params.get("to")
        if to in self.cast:
            holds = self.things.get(self.cast[to].get("holds"))
            goal = holds.point("tip") if holds and holds.points["tip"] and holds is not thing else self.hand(to)
        elif to in self.things and to != thing.id:
            goal = self.things[to].middle()
        else:
            goal = (SPOTS.get(to, 0.5) * self.w, thing.middle()[1])
        self.show(thing, begin)
        if thing.id in self.labelled and thing.name != "sign":  # The label flies with it and stays in the picture.
            half = self.c.width_of(thing.given["label"]) * self.LABEL / 2 + 16
            goal = (max(self.w * 0.1 + half, min(self.w * 0.9 - half, goal[0])), goal[1])
        goal = (goal[0], goal[1] + (thing.high * thing.scale / 2 if thing.level == "ground" else 0))
        start, end = self.local(thing.parent, thing.now), self.local(thing.parent, goal)
        far = math.dist(start, end)
        length = max(380, min(900, far * 0.9))
        name = self.name(thing.id)
        if thing.name in DIRECTED and abs(end[0] - start[0]) > 60:
            thing.side = 1 if end[0] > start[0] else -1
            self.clip(name + "_in", "scale", begin, value=[thing.side, 1])
        middle = [round((start[0] + end[0]) / 2), round(min(start[1], end[1]) - (min(140, far * 0.22) if far > 420 else 190))]
        self.clip(name, "position", begin, length, keys=[(0, start, "ease_out"), (0.5, middle, "ease_in"), (1, end, "linear")])
        thing.now = (round(goal[0]), round(goal[1]))
        into = to in self.things and self.things[to].name in CONTAINERS
        if into or to in self.things and self.things[to].high > thing.high:  # It goes in.
            thing.scale = round(min(0.5, self.things[to].wide * 0.5 / thing.wide), 2)
            self.clip(name, "scale", begin + length * 0.55, length * 0.45, to=[thing.scale, thing.scale])
        if into and not self.returns(thing, begin):
            self.clip(name, "opacity", begin + length, 120, to=0)
            self.gone(thing, begin + length)
            goal = self.name(self.things[to].id)
            k = self.things[to].scale
            self.clip(goal, "scale", begin + length, 300, keys=[(0, [k, k], "ease_out"), (0.4, [round(k * 1.14, 2), round(k * 0.86, 2)], "ease_out"), (1, [k, k], "linear")])
        return [begin + length]

    def returns(self, thing, begin):
        """Whether something still happens to it later."""
        beats = [beat for _, _, beat in self.beats]
        return any(beat.get("params", {}).get("thing") == thing.id for beat, at in zip(beats, self.c.moments(beats)) if at > begin)

    def size(self, thing, begin, factor):
        most = min(self.w * 0.8 / thing.wide, (self.ground - 90) / thing.high)
        thing.scale = round(max(0.45, min(thing.scale * factor, max(1, most), 2.6)), 2)
        self.show(thing, begin)
        self.clip(self.name(thing.id), "scale", begin, 520, to=[thing.scale, thing.scale], easing="ease_out")

    def do_grow(self, thing, params, begin):
        self.size(thing, begin, 1.6)

    def do_shrink(self, thing, params, begin):
        self.size(thing, begin, 0.55)

    def do_shake(self, thing, params, begin):
        self.show(thing, begin)
        self.clip(self.name(thing.id), "rotation", begin, 640, keys=[(i / 8, [0, 9][i % 2] * (-1) ** (i // 2), "ease_in_out") for i in range(8)] + [(1, 0, "linear")])

    def do_burst(self, thing, params, begin):
        """It blows up, and only smoke is left."""
        x, y = thing.middle()
        size = max(260, min(720, max(thing.wide, thing.high) * thing.scale * 1.7))
        self.count += 1
        name = f"{self.name(thing.id)}_boom{self.count}"
        self.add(name, type="group", stages=[self.stage], layer="characters_front", z=70, transform={"position": [round(x), round(y)]})
        self.element("thing", name, "the explosion", size, size)
        number = 0
        for part in kit.PROPS["explosion"]["parts"]:
            for shape in draw(part, size / 100):
                self.add(f"{name}_{number}", parent=name, z=number, **shape)
                number += 1
        self.c.clip(f"{name}_hide", type="set", target=name, property="opacity", start_ms=0, value=0)
        self.clip(name, "opacity", max(begin, 1), value=1)
        self.clip(name, "scale", begin, 520, keys=[(0, [0.2, 0.2], "ease_out"), (0.4, [1.15, 1.15], "ease_in_out"), (1, [0.95, 0.95], "linear")])
        if self.fades:
            self.clip(name, "opacity", begin + 620, 260, to=0)
        if not self.falls_off(thing, begin + 130):
            self.clip(self.name(thing.id), "opacity", begin + 130, value=0)
        for i in range(1, thing.copies + 1):  # The pile goes with it.
            self.clip(f"{self.name(thing.id)}_c{i}", "opacity", begin + 130, value=0)
        self.gone(thing, begin + 130)
        self.bump(begin, 34)

    def do_vanish(self, thing, params, begin):
        if not self.falls_off(thing, begin + 80):
            self.clip(self.name(thing.id), "scale", begin, 300, to=[0.3, 0.3], easing="ease_in")
            self.clip(self.name(thing.id), "opacity", begin + 80, 220, to=0)
        for i in range(1, thing.copies + 1):
            self.clip(f"{self.name(thing.id)}_c{i}", "opacity", begin + min(700, 20 * i), 160, to=0)
        self.gone(thing, begin + 200)

    def falls_off(self, thing, begin):
        """Who stood on something that is gone falls to the ground, and goes on talking. Only the thing itself is hidden then."""
        riders = [each for each in self.cast.values() if each.get("parent") is thing]
        if not riders:
            return False
        name = self.name(thing.id)
        for shape in [each["id"] for each in self.c.objects if each.get("parent") == name + "_in" and each["id"][len(name) + 1:].isdigit()] + [self.name(thing.id + "_label")] * (thing.id in self.labelled):
            self.clip(shape, "opacity", begin, value=0)
        floor = (self.front if self.place != "ocean" else self.ground + 60) + 10
        for each in riders:
            who = next(id for id, one in self.cast.items() if one is each)
            to = floor - (FLOATS * self.zoom if who == "octopus" else 0)
            start = self.local(thing, (each["x"], each["y"]))
            each["y"] = thing.at[1] + (to - thing.now[1]) / thing.scale
            self.clip(each["name"], "position", begin, 420, from_=start, to=self.local(thing, (each["x"], each["y"])), easing="ease_in")
        self.bump(begin + 420, 20)
        return True

    def gone(self, thing, begin):
        thing.shown, thing.pile = False, None
        words = getattr(self, "written", {}).pop(thing.id, None)
        if words:
            self.clip(words, "opacity", begin, value=0)

    def mark(self, thing, begin, shapes):
        self.show(thing, begin)
        self.count += 1
        name = f"{self.name(thing.id)}_mark{self.count}"
        size = max(110, min(300, min(thing.wide, thing.high) * 0.8))
        middle = -thing.high / 2 if thing.level == "ground" else 0
        self.add(name, type="group", parent=self.name(thing.id), z=95, transform={"position": [0, round(middle)]})
        number = 0
        for part in shapes:
            for shape in draw(part, size / 100):
                self.add(f"{name}_{number}", parent=name, z=number, **shape)
                number += 1
        self.c.clip(f"{name}_hide", type="set", target=name, property="opacity", start_ms=0, value=0)
        self.clip(name, "opacity", max(begin, 1), value=1)
        self.clip(name, "scale", begin, 240, keys=[(0, [2, 2], "ease_in"), (0.7, [0.92, 0.92], "ease_out"), (1, [1, 1], "linear")])

    def do_cross_out(self, thing, params, begin):
        self.mark(thing, begin, [{"shape": "stick", "x": 50, "y": 50, "w": 150, "h": 20, "color": "red", "turn": turn, "flat": True} for turn in (45, -45)])

    def do_tick(self, thing, params, begin):
        self.mark(thing, begin, [{"shape": "circle", "x": 50, "y": 50, "w": 100, "h": 100, "color": "green"}, {"shape": "stick", "x": 36, "y": 60, "w": 32, "h": 14, "color": "white", "turn": 45, "flat": True}, {"shape": "stick", "x": 60, "y": 50, "w": 58, "h": 14, "color": "white", "turn": -52, "flat": True}])

    def act(self, params, begin):
        each = self.cast.get(params.get("who"))
        if not each:
            return
        name, how, length = each["name"], params.get("how", "react"), 900
        if how in ("fall", "shiver"):
            keys = [(0, 0, "ease_in"), (0.35, 78 * each["side"], "ease_out"), (0.45, 70 * each["side"], "ease_in"), (0.55, 78 * each["side"], "linear"), (1, 78 * each["side"], "linear")] if how == "fall" else [(i / 10, 2.4 * (-1) ** i, "linear") for i in range(10)] + [(1, 0, "linear")]
            self.clip(name, "rotation", begin, length, keys=keys)
            if how == "fall":
                self.bump(begin + 320, 22)
            return
        if each.get("holds") or how not in MOVES or how == "shrug" and params["who"] == "octopus" or how == "gesture" and params["who"] == "octopus":
            self.clip(name, "position", begin, 420, keys=[(0, self.local(each["parent"], (each["x"], each["y"])), "ease_out"), (0.45, self.local(each["parent"], (each["x"], each["y"] - 46)), "ease_in"), (1, self.local(each["parent"], (each["x"], each["y"])), "linear")])
            return
        length = min(length, self.c.end - begin - 60)
        for clip in list(self.c.clips):  # It takes the place of what was copied from the studio.
            if clip.get("target") == name and clip["type"] == "action" and clip["action"] not in ("express", "set_mood"):
                start = clip["start_ms"] if "start_ms" in clip else self.c.time(clip["start_ref"])
                if start < begin + length + 250 and start + clip["duration_ms"] + 250 > begin:
                    self.c.clips.remove(clip)
        if length >= 300 and self.busy.get((name, "action"), 0) <= begin:
            self.count += 1
            self.c.clip(f"{self.id}_m{self.count:03}", type="action", target=name, action=how, start_ms=round(begin), duration_ms=length, **({"params": {"kind": "surprised"}} if how == "react" else {}))
            self.busy[name, "action"] = begin + length + 250


def rig(who, kept={}):
    if who not in kept:
        kept[who] = read_json(HOME / f"templates/characters/{who}.json")
    return kept[who]


# ---- Clock and counter ----

def gauges(c):
    """The clock and the counter that show how it gets worse. They are there while they are announced, large and in the middle,
    and then make room for the picture."""
    lines = [line for line in c.lines if line.get("gauge")]
    if not lines:
        return
    tall = c.board.get("format", "wide") == "vertical"
    stages = [stage["id"] for stage in c.stages]

    def counted(count, unit):
        return f"{count:,} {unit[:-1] if count == 1 and unit.endswith('s') and not unit.endswith('ss') else unit}".strip()

    texts = [counted(line["gauge"].get("count", 0), line["gauge"].get("unit", "")) for line in lines]
    clocks = [line["gauge"].get("clock", "") for line in lines]
    big = min(78, (c.surface.room[0] - 330) / max(map(c.width_of, texts)))
    wide = 190 + max(max(map(c.width_of, texts)) * big, max(map(c.width_of, clocks)) * 50) + 40
    grown = 1.1 if tall else 1.0
    c.objects.append({"id": "gauge", "type": "group", "stages": stages, "layer": "overlay", "z": 20, "transform": {"position": [round((1080 if tall else 1920) / 2 - wide * grown / 2), 170 if tall else 60], "scale": [grown, grown]}})

    c.elements.append({"id": "gauge", "kind": "panel", "of": "the counter", "stage": None, "wide": wide, "high": 152, "aside": wide / 2, "lift": 76})

    def inner(id, z, at, **fields):
        c.objects.append({"id": id, "parent": "gauge", "z": z, "transform": {"position": [round(v) for v in at]}, **fields})

    inner("gauge_panel", 0, (wide / 2, 76), type="shape", shape="rect", size=[round(wide), 152], corner_radius=34, fill="#17131CF2", stroke="#FFFFFF", stroke_width=5)
    inner("gauge_face", 1, (82, 76), type="shape", shape="ellipse", size=[108, 108], fill="#FBF7EA", stroke="#D8483F", stroke_width=11)
    for name, long, thick in (("minute", 40, 8), ("hour", 26, 10)):
        inner("gauge_" + name, 2, (82, 76), type="shape", shape="line", points=[[0, 6], [0, -long]], stroke=INK, stroke_width=thick)
    room = wide - 170  # The words begin at the left edge of this room, whatever they are.
    inner("gauge_time", 3, (160 + room / 2, 40), type="text", text=clocks[0] or " ", style="title", size=50, align="left", max_width=round(room), color="#FFFFFF")
    inner("gauge_count", 3, (160 + room / 2, 104), type="text", text=texts[0] or " ", style="title", size=round(big), align="left", max_width=round(room), color=RISING[0])
    if c.starts[lines[0]["id"]] > 0:
        c.clip("gauge_hide", type="set", target="gauge", property="visible", start_ms=0, value=False)
    before, turn = 0, 0
    for number, line in enumerate(lines):
        start, gauge = c.starts[line["id"]], line["gauge"]
        count, unit = gauge.get("count", 0), gauge.get("unit", "")
        color = RISING[min(len(RISING) - 1, round(number * (len(RISING) - 1) / max(1, len(lines) - 1)))]
        gone = start + c.lengths[line["id"]] + 250
        if start > 0:
            c.clip(f"gauge_{number}_show", type="set", target="gauge", property="visible", start_ms=start, value=True)
        if gone < c.end - 60:
            c.clip(f"gauge_{number}_gone", type="set", target="gauge", property="visible", start_ms=gone, value=False)
        c.clip(f"gauge_{number}_time", type="set", target="gauge_time", property="text", start_ms=start, value=clocks[number] or " ")
        c.clip(f"gauge_{number}_color", type="set", target="gauge_count", property="color", start_ms=start, value=color)
        c.clip(f"gauge_{number}_minute", type="tween", target="gauge_minute", property="rotation", start_ms=start, duration_ms=900, **{"from": turn}, to=turn + 720, easing="ease_out")
        c.clip(f"gauge_{number}_hour", type="tween", target="gauge_hour", property="rotation", start_ms=start, duration_ms=900, **{"from": turn / 12 + 90}, to=turn / 12 + 150, easing="ease_out")
        turn += 720
        for step in range(1, 15):  # Fast at first and slower at the end.
            share = 1 - (1 - step / 14) ** 2.2
            value = count if step == 14 else round(before + (count - before) * share)
            c.clip(f"gauge_{number}_count_{step}", type="set", target="gauge_count", property="text", start_ms=start + step * 62, value=counted(value, unit))
        c.counted.append((start + 62, 1 + round(number * 3 / max(1, len(lines) - 1))))  # Higher each time.
        before = count

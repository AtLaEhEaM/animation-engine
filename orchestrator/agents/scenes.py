"""Invents scenes: a place, things and characters that show an idea as something that everybody has seen.

The model says what is there and what happens, in words such as "left" and "big"; pipeline/scenery.py finds the room and
moves it. Things that are not in the kit are drawn by the model from simple shapes. It cannot see, so code looks at the
drawing for it, tells what is wrong, and shows it as letters.
"""
import copy, json, math, re

from ..documents import slug
from ..feedback import block, fault
from ..pictures import places, props as kit
from ..pictures.shapes import COLORS, SHAPES, extent
from ..pipeline.scenery import FIRST_SEEN, LEVELS, SIZES, SPOTS
from ..providers import ProviderError
from . import many, obj, one_of, text

OWN = "draw_it_yourself"
FACES = {"balthazar": ["neutral", "confused", "worried", "excited", "angry", "surprised", "exhausted", "smug", "panicked"], "octopus": ["neutral", "happy", "excited", "smug", "annoyed", "confused", "focused", "shocked", "satisfied"]}
HOW = ["jump", "shrug", "think", "wave", "react", "fall", "shiver"]
ACTIONS = {
    "appear": ("the thing pops up. It is not there before", ("thing",)),
    "fall_in": ("the thing crashes down from above. It is not there before", ("thing",)),
    "pile_up": ("many copies of the thing rain down and make a pile. count is the true number, such as 10000. It is not there before", ("thing", "count")),
    "fly_to": ("the thing moves to another thing, onto the hook or into the hand of a character, or to one of the spots", ("thing", "to")),
    "grow": ("the thing swells", ("thing",)), "shrink": ("the thing gets smaller", ("thing",)), "shake": ("the thing rattles", ("thing",)),
    "burst": ("the thing explodes and is gone", ("thing",)), "vanish": ("the thing disappears", ("thing",)),
    "write": ("one to three big words or a number jump in over the thing", ("thing", "text")),
    "cross_out": ("a big red cross over the thing: wrong, forbidden", ("thing",)), "tick": ("a green tick on the thing: right, safe", ("thing",)),
    "act": ("a character does something: " + ", ".join(HOW), ("who", "how"))}
SCENE = {"id": "scene", "description": "A cartoon scene.", "props_schema": obj(), "actions": [{"name": name} for name in ACTIONS], "example": {"props": {}}}
EXAMPLE = {  # About something that the channel hardly asks for, because small models like to copy.
    "place": "road", "time": "sunset",
    "cast": [{"who": "balthazar", "spot": "far_left", "face": "panicked", "holds": "my_coffee", "on": ""}],
    "things": [{"id": "my_coffee", "drawing": "coffee", "looks": "", "spot": "left", "level": "air", "size": "small", "label": ""}, {"id": "red_car", "drawing": "car", "looks": "", "spot": "middle", "level": "ground", "size": "big", "label": "thread A"},
               {"id": "lorry", "drawing": "truck", "looks": "", "spot": "far_right", "level": "ground", "size": "big", "label": "thread B"}, {"id": "bridge", "drawing": OWN, "looks": "a narrow stone bridge with one arch", "spot": "middle", "level": "ground", "size": "huge", "label": ""}],
    "beats": [{"action": "fly_to", "thing": "red_car", "to": "bridge", "line": "line_07", "word": "enters"}, {"action": "shake", "thing": "lorry", "line": "line_07", "word": "refuses"}, {"action": "write", "thing": "red_car", "text": "STUCK", "line": "line_08", "word": "forever"}]}
DRAWN = {name: [{key: part.get(key, 0) for key in ("shape", "x", "y", "w", "h", "turn", "color")} for part in kit.PROPS[name]["parts"]] for name in ("robot", "cake")}
GRID = 100
MOST_PARTS = 16


def schema(lines, running=None):
    ids = [line["id"] for line in lines]
    name = text(24)
    fields = {"thing": name, "to": name, "count": {"type": "integer", "minimum": 2}, "text": text(16), "who": one_of(FACES), "how": one_of(HOW)}
    beats = many({"anyOf": [obj(action={"const": action}, **{each: fields[each] for each in needs}, line=one_of(ids), word=text(24)) for action, (_, needs) in ACTIONS.items()]}, 2, 6)
    if running:
        return obj(beats=beats)
    everyone = sorted({face for faces in FACES.values() for face in faces})
    return obj(place=one_of(places.PLACES), time=one_of(places.SKIES), cast=many(obj(who=one_of(FACES), spot=one_of(SPOTS), face=one_of(everyone), holds=text(24, 0), on=text(24, 0)), 0, 2),
               things=many(obj(id=name, drawing=one_of([*kit.PROPS, OWN]), looks=text(120, 0), spot=one_of(SPOTS), level=one_of(LEVELS), size=one_of(SIZES), label=text(14, 0)), 1, 6), beats=beats)


def scene(ask, chunk, lines, running=None, mistakes=(), sheet=None, last=None, think=True):
    """The props and beats of a scene. `running` is the scene that goes on, with its beats so far."""
    said = "\n".join(f"{line['id']} {line['speaker'].upper()}: {line['text']}" for line in lines)
    does = "\n".join(f"- {name} ({', '.join(needs)}): {told}" for name, (told, needs) in ACTIONS.items())
    if running:
        frame = f"""This scene is already on the screen and goes on:
{told(running)}
Its things: {', '.join(each['id'] for each in running['props']['things'])}. Its characters: {', '.join(each['who'] for each in running['props'].get('cast', [])) or 'none'}.
Give only beats: what happens next. Bring in nothing new."""
    else:
        frame = f"""Places:
{chr(10).join(f"- {name}: {about}" for name, about in places.PLACES.items())}

Things that are ready:
{kit.listing()}
For anything else that the idea needs, take "{OWN}" and say in looks what it looks like, in shapes and colours. Do that once, at most twice, for the thing that makes the scene special. looks is empty for ready things.

Fields:
- cast: Balthazar (a tired programmer) and the octopus, if they are in it. Someone who does something himself is funnier than someone who watches. holds is the id of the thing in the hand, on the id of the thing that he stands on, both empty if there is none.
- things: 2 to 5. spot is the place from left to right, level is ground, air or sky. Spread them out. label is what the thing stands for, in one or two words, on the things that mean something; empty for the others.
"""
    prompt = f"""Build one scene of a funny cartoon that explains programming.

What is said meanwhile:
{said}

The idea: {chunk['visual_concept']}
{"The facts behind it: " + sheet['central_idea'] if sheet else ""}

{frame}

What can happen, as beats:
{does}

An example of the form, about something else. Use none of it:
{json.dumps(EXAMPLE, ensure_ascii=False)}

Rules:
- A viewer without sound must see what goes on. Show the thing that is said at the moment when it is said: line is the line, word is a word copied from it.
- 3 to 5 beats in the order of the words. The most important one is big: a crash, a pile, an explosion, a catch.
- thing and to are ids from things. to can also be balthazar, octopus or a spot.
- Numbers come from what is said. Labels and texts are short, and never describe the scene."""
    if mistakes:
        prompt += block(mistakes, last)
    return ask("scene designer", prompt, schema(lines, running), "You turn dry ideas into funny pictures that everybody understands at once.", think=think)


def tidy(answer, running=None):
    """The scene with IDs that match, and without what has only one sensible meaning."""
    out = copy.deepcopy(answer)
    if running:
        things, cast = copy.deepcopy(running["props"]["things"]), running["props"].get("cast", [])
    else:
        things, cast, named = [], [], {}
        for each in out["things"]:
            id = slug(each["id"])[:20].strip("_") or each["drawing"]
            if id in FACES or id in SPOTS:
                id += "_thing"
            while any(other["id"] == id for other in things):
                id += "_2"
            things.append({**{k: v for k, v in each.items() if v != ""}, "id": id})
        for each in out["cast"]:
            if any(other["who"] == each["who"] for other in cast):
                continue
            person = {k: v for k, v in each.items() if v != ""}
            if person["face"] not in FACES[person["who"]]:
                person["face"] = {"worried": "confused", "angry": "annoyed", "panicked": "shocked", "surprised": "shocked", "exhausted": "annoyed", "happy": "excited", "annoyed": "angry", "focused": "neutral", "shocked": "surprised", "satisfied": "smug"}.get(person["face"], "neutral")
            for key in ("holds", "on"):
                if key in person:
                    person[key] = meant(person[key], things) or bring(person[key], things, person)
                    if not person[key]:
                        del person[key]
            if person.get("on") == person.get("holds"):
                person.pop("on", None)
            cast.append(person)
        held = [person.get("holds") for person in cast if "holds" in person]
        if len(held) == 2 and held[0] == held[1]:
            del cast[1]["holds"]
        for person in cast:  # What is held is not stood on by the other one.
            if person.get("on") in held:
                del person["on"]
    beats, here = [], seen({each["id"] for each in things}, running["beats"] if running else out["beats"], things, bool(running))
    for each in out["beats"]:
        params = {k: v for k, v in each.items() if k not in ("action", "line", "word")}
        for key in ("thing", "to"):
            if key in params:
                found = meant(params[key], things)
                if key == "to" and not found:
                    word = slug(params["to"])
                    found = next((who for who in FACES if who in word or who == "octopus" and "octavius" in word), None) or next((spot for spot in SPOTS if spot == word), None)
                params[key] = found or params[key]
        if each["action"] in FIRST_SEEN and any(person.get("holds") == params.get("thing") or person.get("on") == params.get("thing") for person in cast):
            continue  # It is in somebody's hand or under his feet from the start.
        action, thing = each["action"], params.get("thing")
        if action in FIRST_SEEN and here.get(thing):  # What is there already cannot come in again.
            action, params = {"appear": ("shake", {"thing": thing}), "fall_in": ("pile_up", {"thing": thing, "count": 3})}.get(action, (action, params))
        if thing in here:
            here[thing] = action not in ("burst", "vanish") and (here[thing] or action in FIRST_SEEN)
        beats.append({"action": action, "line": each["line"], "word": each["word"], "params": params})
    return things, cast, beats


def counters(lines):
    """The number that the counter shows while a line is said, for the lines where it is on the screen."""
    out, now = {}, None
    for line in lines:
        now = line.get("gauge") or (None if line.get("part") in ("fix", "lesson") else now)
        if now:
            out[line["id"]] = now
    return out


def recount(things, beats, counters):
    """One picture shows one number: while the counter is there, the pile of what it counts has the counter's number,
    and other piles have none."""
    by_id, piles = {each["id"]: each for each in things}, {}
    for beat in beats:
        gauge = counters.get(beat["line"])
        if not gauge:
            continue
        params, thing = beat["params"], by_id.get(beat["params"].get("thing"), {})
        words = [word.rstrip("s") for word in slug(gauge.get("unit", "")).split("_") if len(word) > 2]
        if beat["action"] == "pile_up" and params.get("count", 0) > 3:
            named = " ".join(str(thing.get(key, "")) for key in ("id", "label", "drawing", "looks")).lower()
            piles.setdefault(gauge["count"], []).append((any(word in named for word in words), params))
        elif beat["action"] == "write" and (found := re.fullmatch(r"[x\u00d7]?\s*(\d[\d,. ]*)\s*(\D*)", params.get("text", "").strip(), re.I)):
            unit = slug(found[2]) if found[2].strip() else ""
            if params["text"].strip()[0] in "xX\u00d7" or any(word in unit for word in words):
                params["text"] = f"\u00d7 {gauge['count']:,}"
    for count, found in piles.items():
        counted = [params for fits, params in found if fits] or [max((params for _, params in found), key=lambda params: params["count"])]
        for _, params in found:
            if any(params is each for each in counted):
                params["count"] = max(2, count)
            else:
                del params["count"]


def seen(ids, beats, things, after):
    """Which things are there before the first beat, or after the last one."""
    first, now = {}, {}
    for beat in beats:
        thing = beat["params"].get("thing") if "params" in beat else meant(beat["thing"], things) if "thing" in beat else None
        first.setdefault(thing, beat["action"] not in FIRST_SEEN)
        now[thing] = beat["action"] not in ("burst", "vanish")
    return {id: (now if after else first).get(id, True) for id in ids}


def meant(name, things):
    """The ID that the model meant."""
    word = slug(str(name))
    exact = [each["id"] for each in things if each["id"] == word]
    near = [each["id"] for each in things if each["drawing"] == word] or [each["id"] for each in things if len(word) > 2 and (word in each["id"] or each["id"] in word)]
    return exact[0] if exact else near[0] if len(near) == 1 else None


def bring(name, things, person):
    """Something ready that a character holds or stands on, although it was not among the things."""
    word = slug(str(name))
    if word not in kit.PROPS or len(things) >= 7:
        return None
    things.append({"id": word, "drawing": word, "spot": person["spot"], "level": "ground", "size": "medium"})
    return word


def faults(things, cast, beats, lines, chunk, running=None):
    """What is wrong with a scene, in words for the model."""
    out, where = [], {"chunk": chunk["id"]}
    ids, people = {each["id"] for each in things}, {each["who"] for each in cast}
    texts = {line["id"]: line["text"] for line in lines}
    there = seen(ids, running["beats"] if running else beats, things, bool(running))
    for number, beat in enumerate(beats, 1):
        place = {**where, "line": beat["line"], "says": texts.get(beat["line"]), "beat": number, "action": beat["action"]}
        params = beat["params"]
        if beat["action"] == "act":
            if params["who"] not in people:
                out.append(fault(f"{params['who']} is not in the scene", allowed=", ".join(people) or "nobody", fix=None if running else "add him to cast, or use another beat", **place))
            continue
        if params["thing"] not in ids:
            out.append(fault("there is no thing with this id", wrote=params["thing"], allowed=", ".join(sorted(ids)), **place))
            continue
        if beat["action"] == "fly_to" and params["to"] not in ids | people | set(SPOTS):
            out.append(fault("it flies to something that is not in the scene", wrote=params["to"], allowed=", ".join(sorted(ids | people)) + " or a spot", **place))
        if beat["action"] == "fly_to" and params["to"] == params["thing"]:
            out.append(fault("a thing cannot fly to itself", wrote=params["to"], fix="name where it goes", **place))
        if beat["action"] in FIRST_SEEN:
            there[params["thing"]] = True
        elif not there[params["thing"]]:
            out.append(fault(f"{params['thing']} is used before it is there or after it is gone", fix="bring it in with appear or fall_in first, or put this beat earlier", **place))
        if beat["action"] in ("burst", "vanish"):
            there[params["thing"]] = False
    for each in things:
        if each["drawing"] == OWN and not each.get("looks"):
            out.append(fault("a thing that you draw yourself needs a description", field=f"things {each['id']}, looks", fix="say what it looks like, or take a ready drawing", **where))
    if len(beats) < 2:
        out.append(fault("almost nothing happens", measured=f"{len(beats)} beats", allowed="3 to 5", fix="show what is said as something that moves", **where))
    if not running and len({each["id"] for each in things} & set(slug(each["id"]) for each in EXAMPLE["things"])) >= 2:
        out.append(fault("this is the scene of the example", fix="build a scene for the idea of this part", **where))
    return out


def told(visual, lines=()):
    """A scene in plain words, so that a model can judge what a viewer sees."""
    props, texts = visual["props"], {line["id"]: line["text"].split() for line in lines}
    names = {each["id"]: (each.get("looks") or kit.PROPS.get(each["drawing"], {"about": each["drawing"]})["about"]) + (f' with the label "{each["label"]}"' if each.get("label") else "") for each in props["things"]}
    held = {each["holds"] for each in props.get("cast", []) if "holds" in each} | {each["on"] for each in props.get("cast", []) if "on" in each}
    later = {beat["params"].get("thing") for beat in visual["beats"] if beat["action"] in FIRST_SEEN}
    out = [f"Place: {places.PLACES[props['place']]}, {props.get('time', 'day')}."]
    for each in props.get("cast", []):
        out.append(f"{each['who'].capitalize()} stands {each['spot'].replace('_', ' ')}{', on: ' + names[each['on']] if 'on' in each else ''}{', holding: ' + names[each['holds']] if 'holds' in each else ''}, looking {each['face']}.")
    out += [f"{each['spot'].replace('_', ' ').capitalize()}, {'on the ground' if each['level'] == 'ground' else 'in the ' + each['level']}: {names[each['id']]} ({each['size']})." for each in props["things"] if each["id"] not in held | later]
    for beat in visual["beats"]:
        params = beat.get("params", {})
        word = f'At "{texts[beat["at"]["ref"]][beat["at"]["word"]]}"' if beat["at"]["ref"] in texts and beat["at"].get("word", 99) < len(texts[beat["at"]["ref"]]) else "Then"
        if beat["action"] == "act":
            out.append(f"{word}: {params['who']} does this: {params['how']}.")
        else:
            thing, to = names.get(params["thing"], params["thing"]), params.get("to")
            out.append(f"{word}: {thing}: " + {"appear": "pops up", "fall_in": "crashes down from above", "pile_up": f"{params.get('count', 'many')} of them rain down into a pile", "fly_to": f"flies to: {names.get(to, to)}", "grow": "swells", "shrink": "gets smaller", "shake": "rattles", "burst": "explodes",
                                               "vanish": "disappears", "write": f'the words "{params.get("text")}" jump in over it', "cross_out": "is crossed out in red", "tick": "gets a green tick"}[beat["action"]] + ".")
    return "\n".join(out)


def judge(ask, visual, lines, chunk, think=True):
    """What somebody would change who only sees the picture. None if it works."""
    said = "\n".join(f"{line['speaker'].upper()}: {line['text']}" for line in lines)
    prompt = f"""A cartoon scene is meant to show this idea: {chunk['visual_concept']}

This is what the viewer sees, in order:
{told(visual, lines)}

This is what the viewer hears meanwhile:
{said}

Judge as someone who knows nothing about programming.
- understood: what the pictures alone tell you, in one sentence.
- works: true if that is what is said, or a comparison that fits it. False if the pictures show something else, contradict the words, or if nothing important happens.
- change: if it does not work, the one change that helps most, naming the things and beats. Otherwise empty."""
    answer = ask("picture critic", prompt, obj(understood=text(240), works={"type": "boolean"}, change=text(300, 0)), "You are strict but fair. A funny comparison that fits is good.", think=think)
    if answer["works"] or not answer["change"].strip():
        return None
    return fault(f"a viewer would understand this instead: {answer['understood']}", chunk=chunk["id"], fix=answer["change"])


# ---- Things that the model draws ----

def drawing_schema():
    number = lambda low, high: {"type": "integer", "minimum": low, "maximum": high}
    return obj(parts=many(obj(shape=one_of(SHAPES), x=number(-20, 120), y=number(-20, 120), w=number(1, 140), h=number(1, 140), turn=number(-180, 180), color=one_of(COLORS)), 3, MOST_PARTS))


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
    """The drawing as text: each letter is the part that is seen there. A model that cannot see can read this."""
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


def draw(ask, looks, picture, looks_again=True, think=True):
    """The parts of a thing that is not in the kit. The model draws it, then looks at it as letters and corrects it."""
    rules = f"""The grid goes from 0,0 (upper left) to 100,100 (lower right). x and y are the middle of a part, w and h its width and height, turn turns it clockwise in degrees. Later parts cover earlier ones.
Shapes: {", ".join(SHAPES)}. A stick is a bar with round ends. half_circle, triangle and arch have their flat side down; bowl has it up. ring, arc, hook, squiggle and smile are lines.
Colours: {", ".join(COLORS)}.
All shapes get a dark outline and shading by themselves."""
    prompt = f"""Draw this for a cartoon: {looks}
It belongs to this scene: {picture}

{rules}

Two good drawings of other things:
robot: {json.dumps(DRAWN['robot'])}
piece of cake: {json.dumps(DRAWN['cake'])}

Think of the two or three things that make it recognisable at once, then build it like that: first the large shapes at the back, then the parts on them, last the small details such as eyes, buttons or bolts. Parts that belong together touch or overlap. Use 5 to 12 parts and the whole grid. Straight parts stand straight."""
    clean = lambda answer: [{k: v for k, v in part.items() if k != "turn" or v} for part in answer["parts"]]
    parts = clean(ask("prop artist", prompt, drawing_schema(), "You draw clear, funny cartoon things from simple shapes.", think=think))
    best = (len(flaws(parts)), parts)
    for turn in range(2 if looks_again else 0):
        found = flaws(parts)
        if turn and not found:
            break
        listing = "\n".join(f"{name}: {json.dumps(part)}" for name, part in zip(letters(len(parts)), parts))
        again = f"""You drew this for a cartoon: {looks}

Its parts:
{listing}

{rules}

This is how it looks. Each letter is the part that is seen there, a dot is empty:
{as_letters(parts)}
{"What is wrong with it:" + chr(10) + chr(10).join("- " + each for each in found) if found else ""}
Would everybody recognise it at once? Correct what is wrong, in the wrong place, has the wrong size or is missing, and keep what is good. Give all parts again."""
        try:
            parts = clean(ask("prop artist", again, drawing_schema(), "You look closely at your own drawings and improve them.", think=think))
        except ProviderError as error:
            if error.permanent:
                raise
            break  # The first drawing is kept.
        now = len(flaws(parts))
        if now <= best[0]:
            best = (now, parts)
    return best[1]

"""The infographics of a video. Code decides where they are, so every video has them, and how they look. The model only says
what is in them, and if it cannot, they are made from the plan of the story.

pipeline/infographic.py draws them: cards with a drawing, a name and a number, which come in one after another.
"""
from ..feedback import block, fault
from ..providers import ProviderError
from . import many, obj, one_of, text
from .doubts import numbers, plain
from .researcher import as_text

KINDS = {"steps": "what leads to what, two to four steps in their order, with arrows between them", "comparison": "exactly two things that are often mixed up, side by side", "facts": "two to four numbers or parts that one has to know"}
TRIES = 2


def said_by(part, who="octopus"):
    return " ".join(line["text"] for line in part if line["speaker"] == who)


def chosen(parts):
    """The numbers of the parts that get one, from 0: the part in the middle that tells most, and the last one, which sums up."""
    who = "octopus" if any(said_by(part) for part in parts) else "balthazar"
    last = max((i for i, part in enumerate(parts) if said_by(part, who)), default=None)
    if last is None or len(parts) < 4:
        return []
    middle = [i for i in range(2, last) if said_by(parts[i], who) and any(line.get("part") in ("step", "fix") for line in parts[i])]
    middle = [i for i in middle if i < last - 1] or middle  # Not two after each other.
    tells = lambda i: (min(3, len(numbers(said_by(parts[i], who)))), len(said_by(parts[i], who)))
    found = []
    for share in range(max(1, len(parts) // 12)):  # A long video has one for about every minute.
        stretch = max(1, len(parts) // 12)
        here = [i for i in middle if len(parts) * share // stretch <= i < len(parts) * (share + 1) // stretch and not any(abs(i - other) < 2 for other in found)]
        found += [max(here, key=tells)] if here else []
    return [*found, last]


def flaws(info, known):
    """What is wrong with one infographic."""
    out, items = [], info["items"]
    if info["kind"] == "comparison" and len(items) != 2:
        out.append(fault("a comparison has exactly two items", field="items", fix="give two items, or take another kind"))
    if len({plain(item["name"]) for item in items}) < len(items):
        out.append(fault("the same name stands there twice", field="items", fix="give each item another name"))
    for i, item in enumerate(items, 1):
        odd = sorted(numbers(f"{item['name']} {item['value']} {item['says']}") - known)
        if odd:
            out.append(fault("this number is in no fact", field=f"items {i}", wrote=", ".join(f"{value:g}" for value in odd), fix="take a number from the facts, or leave it out"))
    return out


def tidy(info):
    """Leaves out what says nothing: a value without a number, and words that only repeat the name."""
    items = []
    for item in info["items"]:
        item = {key: value.strip(" .,:;*") for key, value in item.items()}
        if item["value"] and not any(letter.isdigit() for letter in item["value"]):
            item["says"], item["value"] = item["says"] or item["value"], ""
        for key in ("says", "value"):
            if plain(item[key]) == plain(item["name"]):
                item[key] = ""
        items.append(item)
    return {**info, "title": info["title"].strip(" .,:;*"), "items": items}


def short(words, most=16):
    """The first words that fit."""
    out = ""
    for word in words.split():
        if len(f"{out} {word}".strip()) > most:
            break
        out = f"{out} {word}".strip()
    return out or words[:most]


def from_plan(sheet, script, idea, sums_up):
    """An infographic that needs no model: the counter as it climbs, or the steps of the story, or the terms of the lesson."""
    item = lambda what, name, value="": {"what": what[:40], "name": short(name), "value": value, "says": ""}
    gauges = [line["gauge"] for line in script["lines"] if line.get("gauge")]
    steps = [step["thing"] for step in (idea or {}).get("steps", []) if "thing" in step]
    if len(gauges) > 1:
        return {"title": short(gauges[0]["unit"], 18), "kind": "facts", "items": [item(each["unit"], each["clock"], f"{each['count']:,}") for each in gauges[-4:]]}
    names = steps or [concept["term"] for concept in sheet["concepts"]]
    names = list({plain(short(name)): name for name in names}.values())[:4]
    if len(names) < 2:
        return None
    return {"title": "Remember this" if sums_up else "How it works", "kind": "facts", "items": [item(name, name) for name in names]}


def in_words(info):
    """What it shows, for people."""
    return f"Infographic ({info['kind']}) {info['title']}: " + "; ".join(" ".join(filter(None, (item["value"], item["name"], item["says"] and f"({item['says']})"))) for item in info["items"]) + "."


def design(ask, sheet, script, parts, idea=None, only=None, mistakes=()):
    """{number of the part: infographic}. `only` makes that one anew, for a person who wants another or because the engine refused it."""
    places = chosen(parts) if only is None else [only]
    if not places:
        return {}
    known = numbers(" ".join([as_text(sheet), *(line["text"] for line in script["lines"]), *(f"{line['gauge']['clock']} {line['gauge']['count']}" for line in script["lines"] if line.get("gauge"))]))
    listing = "\n\n".join(f"Infographic {n}, seen while this is said:\n" + "\n".join(f"  {line['speaker'].upper()}: {line['text']}" for line in parts[place]) + ("\nIt is the end of the video, so it sums up what the viewer has to remember." if place == len(parts) - 1 else "") for n, place in enumerate(places, 1))
    prompt = f"""Design the infographics of a short animated video. Each is a title and two to four cards. A card has a drawing, a name and perhaps a number, and comes in when it is talked about.

The topic: {sheet['topic']}

The facts:
{as_text(sheet)}
{f"What the viewer has to know at the end: {idea['answer']}" if idea and idea.get("answer") else ""}

{listing}

For each of the {len(places)}, in this order:
- title: what it shows, at most 18 letters.
- kind: {"; ".join(f'"{name}": {use}' for name, use in KINDS.items())}.
- items: the cards. For each:
    - what: the thing to draw, one to three words, a solid thing with a shape, such as "crankshaft", "heart" or "banknote".
    - name: its name, at most 16 letters.
    - value: the number that counts, with its unit, such as "8" or "90 degrees", copied from the facts. Empty if the facts have none.
    - says: if there is no value, what it does, in at most five words. Else empty.

It explains what is said meanwhile. Use only the facts above, and never a number that is not there."""
    fields = obj(title=text(18), kind=one_of(KINDS), items=many(obj(what=text(40), name=text(16), value=text(12, 0), says=text(30, 0)), 2, 4))
    out, wrong, last = {}, list(mistakes), None
    for _ in range(TRIES):
        try:
            found = ask("infographic designer", prompt + (block(wrong, last) if wrong else ""), obj(infographics=many(fields, len(places), len(places))), "You explain with pictures and very few words. Every number you show is a fact.")
        except ProviderError as error:
            if error.permanent:
                raise
            wrong = getattr(error, "faults", None) or [str(error)]
            continue
        wrong, last = [], found
        for n, (place, info) in enumerate(zip(places, found["infographics"]), 1):
            info = tidy(info)
            bad = flaws(info, known)
            if not bad:
                out[place] = info
            wrong += [f"Infographic {n}: {each}" for each in bad]
        if not wrong:
            break
    for place in places:
        made = out.get(place) or from_plan(sheet, script, idea, place == len(parts) - 1)
        if made:
            out[place] = made
    return out

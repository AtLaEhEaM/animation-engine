"""Decides what is shown while the characters talk: one kind of picture for each chunk, then its content.

What a component is and can do comes from the capability manifest, so a new component of the engine can be used here
without a change. Only its use is explained in USES, and sizes are left to the storyboard compiler.
"""
import copy, json, re

from ..documents import slug
from ..providers import ProviderError
from . import many, obj, one_of, text
from .doubts import doubts, numbers
from .mend import mend
from .researcher import as_text
from .reviewer import WORDS_PER_SECOND

USES = {
    "code.window": "a few lines of real source code",
    "code.terminal": "a program that runs, its output or an error message",
    "diagram.flowchart": "steps, decisions, calls that lead to other calls, or parts of a system that send something to each other",
    "diagram.table": "a comparison of two or three things",
    "diagram.graph": "a tree, a linked list or a network of nodes, each with a name of at most 8 letters",
    "diagram.chart": "numbers from the facts or the script that grow or are compared. Never for something without numbers, because made-up numbers are lies",
    "diagram.steps": "a short list, ticked off one by one",
    "diagram.math": "one formula",
    "memory.stack_heap": "variables, pointers and objects on the stack and the heap",
    "memory.blocks": "a stretch of memory cells with their addresses",
    "data.array": "values in a row that are compared, swapped, looked at or changed one at a time",
    "text": "one or two huge words, for a term, a number or a punch line"}
LAYOUT = {"width", "height", "font_size", "node_size", "cell_width", "cell_height", "cell_size", "stroke_width", "columns_wide", "layout", "position", "line_numbers", "show_addresses", "show_index"}
SKIPPED_ACTIONS = {"scroll_to"}
IDENTITIES = {"id", "frame", "node", "nodes", "path", "pointer", "points_to", "from", "to"}
NAMED = {"memory.stack_heap", "diagram.flowchart", "diagram.graph"}  # Their parts have IDs, which models like to write as "main()".
TEXT = {
    "id": "text", "description": "One or two lines of huge words, each at most 12 letters long.",
    "props_schema": obj(lines=many(obj(text=text(14), color=one_of(["white", "yellow", "red", "green", "blue"])), 1, 2)),
    "actions": [{"name": "pop", "description": "Makes a line jump in. It is hidden before.", "params_schema": obj(line={"type": "integer", "minimum": 1, "maximum": 2}), "example": {"params": {"line": 1}}}],
    "example": {"props": {"lines": [{"text": "MEMORY", "color": "white"}, {"text": "LEAK", "color": "red"}]}}}


def estimate(line):
    return round(len(line["text"].split()) / WORDS_PER_SECOND * 1000) + 100


def split(lines, least=5, most=8):
    """Cuts the lines into chunks of about 7 seconds, best where Balthazar starts something new."""
    lengths, count, best = [estimate(line) for line in lines], len(lines), {(0, 0): (0.0, [])}
    for chunks in range(1, most + 1):
        for end in range(1, count + 1):
            for begin in range(chunks - 1, end):
                if (chunks - 1, begin) not in best:
                    continue
                seconds = sum(lengths[begin:end]) / 1000
                cost = (seconds - 7) ** 2 + (30 * (seconds - 10) if seconds > 10 else 0) + (30 * (4 - seconds) if seconds < 4 else 0) + (0 if lines[begin]["speaker"] == "balthazar" or begin == 0 else 4)
                total = best[chunks - 1, begin][0] + cost
                if (chunks, end) not in best or total < best[chunks, end][0]:
                    best[chunks, end] = (total, best[chunks - 1, begin][1] + [(begin, end)])
    options = [best[c, count] for c in range(min(least, count), most + 1) if (c, count) in best]
    return [lines[a:b] for a, b in min(options, key=lambda o: o[0])[1]]


def available(components):
    """The manifest's components that a chunk can be built on, and big words."""
    known = {c["id"]: c for c in components if c["actions"] and c["id"] in USES}
    return {**{name: known[name] for name in USES if name in known}, "text": TEXT}


def concepts(ask, sheet, script, components):
    """story_chunks.json: which lines belong together, and what each part shows."""
    parts, choices = split(script["lines"]), available(components)
    listing = "\n\n".join(f"Part {i}:\n" + "\n".join(f"  {line['speaker'].upper()}: {line['text']}" for line in part) for i, part in enumerate(parts, 1))
    prompt = f"""Plan the pictures of an animated lesson of about a minute. While the characters talk, the video cuts between them and one picture for each part.

The facts:
{as_text(sheet)}

The script, in {len(parts)} parts:
{listing}

Kinds of pictures:
{chr(10).join(f"- {name}: {USES[name]}" for name in choices)}

For each part give:
- picture: exactly what is drawn, with real names and values from the script, and what moves in it. One or two sentences. Only things that the chosen kind can draw. The characters stand beside it: never mention them, what they do or how they feel.
- kind: the kind of picture that explains this part best. Take "text" for at most two parts, best for the first or the last.
- goes_on: true if this part goes on with the same picture as the part before, for example because the example is taken one step further. The kind must then be the same. Two or three parts on one picture explain better than a new picture each time."""
    schema = obj(parts=many(obj(picture=text(300), kind=one_of(choices), goes_on={"type": "boolean"}), len(parts), len(parts)))
    answer = ask("animation director", prompt, schema, "You plan clear, simple pictures for technical videos.")
    for part, plan in zip(parts, answer["parts"]):  # A chart needs something to compare.
        if plan["kind"] == "diagram.chart" and len(numbers(" ".join(line["text"] for line in part) + " " + as_text(sheet))) < 2:
            plan["kind"] = "diagram.steps"
    chunks = []
    for number, (part, plan) in enumerate(zip(parts, answer["parts"]), 1):
        goes_on = plan["goes_on"] and number > 1 and chunks[-1]["required_components"] == [plan["kind"]] and plan["kind"] != "text"
        chunks.append({"id": f"chunk_{number:02}", "line_ids": [line["id"] for line in part], "estimated_duration_ms": max(1000, min(15000, sum(map(estimate, part)))), "visual_concept": plan["picture"],
                       "preset": "concept_stage", "camera_note": "goes on with the picture before" if goes_on else "new picture", "required_assets": [], "required_components": [plan["kind"]], "transition": "cut" if goes_on else "zoom_through" if number == 2 else "wipe_left"})
    return {"schema_version": "1.0", "kind": "story_chunks", "script_revision": script["revision"], "chunks": chunks}


def simple(schema, depth=0):
    """A schema that a small model can fill: short lists, short texts, no layout."""
    if "anyOf" in schema and all(option.get("type") in ("string", "number") for option in schema["anyOf"]):
        return {"type": "string", "maxLength": 24}
    out = {k: v for k, v in schema.items() if k in ("type", "enum", "const", "required", "additionalProperties", "minItems", "minimum")}
    if schema.get("type") == "object":
        out["properties"] = {name: simple(each, depth + 1) for name, each in schema.get("properties", {}).items() if name not in LAYOUT and name != "allow_invalid" and not (name == "color" and "enum" not in each)}
        out["required"] = [name for name in schema.get("required", []) if name in out["properties"]]
    elif schema.get("type") == "array":
        out["items"], out["maxItems"] = simple(schema["items"], depth + 1), min(schema.get("maxItems", 8), 8)
    elif schema.get("type") == "string" and "enum" not in schema:
        out["maxLength"] = min(schema.get("maxLength", 40), 400 if schema.get("maxLength", 0) >= 1000 else 40)
    elif schema.get("type") in ("integer", "number"):
        out.pop("minimum", None)
    return out


def tidy(component, value, key=""):
    """Makes IDs out of what the model wrote for them, the same way everywhere, so that they still match."""
    if isinstance(value, dict):
        return {k: tidy(component, v, k) for k, v in value.items()}
    if isinstance(value, list):
        return [tidy(component, each, key) for each in value]
    if component in NAMED and key in IDENTITIES and isinstance(value, str):
        return slug(value)
    if isinstance(value, str) and key == "value":  # Small models write "/3" or "value: 3".
        value = re.sub(r"^(?:value)?\s*[/:=]\s*(?=-?\d|$)", "", value) or "?"
    if isinstance(value, str) and re.fullmatch(r"-?\d{1,9}(\.\d{1,4})?", value) and key in ("value", "values", "cells", "rows"):
        return float(value) if "." in value else int(value)
    return value


def described(component):
    """What the model has to know about a component."""
    def fields(schema):
        out = []
        for name, each in simple(schema).get("properties", {}).items():
            told = schema["properties"][name].get("description", "")
            out.append(f"{name}{'' if name in schema.get('required', []) else ' (optional)'}{': ' + told if told else ''}")
        return "; ".join(out) or "none"
    actions = [a for a in component["actions"] if a["name"] not in SKIPPED_ACTIONS]
    example = {k: v for k, v in component["example"]["props"].items() if k not in LAYOUT}
    return "\n".join([f"{component['id']}: {component['description']}", f"props: {fields(component['props_schema'])}", f"Example of props, about another topic, so take only its form and none of its words: {json.dumps(example, ensure_ascii=False)}", "Actions:"]
                     + [f"- {a['name']}: {a['description']} Example of params: {json.dumps(a['example'].get('params', {}), ensure_ascii=False)}" for a in actions])


def find_word(line, wanted):
    """The number of the word in the line that the model meant, or None."""
    plain = lambda s: re.sub(r"[^a-z0-9]", "", s.lower())
    words, wanted = [plain(w) for w in line["text"].split()], [plain(w) for w in wanted.split() if plain(w)]
    for word in wanted:
        if word in words:
            return words.index(word)
    for word in wanted:
        for i, each in enumerate(words):
            if len(word) > 3 and len(each) > 3 and (each.startswith(word[:4]) or word.startswith(each[:4])):
                return i
    return None


def picture(ask, component, chunk, lines, running=None, mistakes=(), sheet=None):
    """A visual of the storyboard. `running` is the visual that this chunk goes on with, with all its beats so far."""
    actions = [a for a in component["actions"] if a["name"] not in SKIPPED_ACTIONS]
    said = "\n".join(f"{line['id']} {line['speaker'].upper()}: {line['text']}" for line in lines)
    so_far = f"""
This picture is already on the screen and goes on. Its props:
{json.dumps(running['props'], ensure_ascii=False)}
What has happened to it so far, in order:
{chr(10).join(json.dumps({'action': b['action'], **({'params': b['params']} if b.get('params') else {})}, ensure_ascii=False) for b in running['beats']) or 'nothing'}
Do not repeat any of this. Only add what happens next.
""" if running else ""
    prompt = f"""Fill in one picture of an animated lesson.

What is said meanwhile:
{said}

What the picture should show: {chunk['visual_concept']}
{"Facts: " + sheet['central_idea'] + " " + " ".join(sheet['examples']) if sheet else ""}

The kind of picture is {described(component)}
{so_far}
Rules:
- Show exactly what is said, with the same names and values. Keep it small: at most 6 items (memory and arrays: at most 8 cells, each with a number or one short word), labels of one to three words, code of at most 6 lines with at most 38 characters each.
- The characters are never in the picture. Labels name things of the lesson, not what is drawn or highlighted.
- Give 2 to 5 beats, in the order in which they are said. Each is one action at the moment when a word is spoken: line is the line, word is a word copied from that line.
- Everything in props is there from the start, unless an action brings it in later. Do not bring in something that is already there, and do not use anything before it is there.
- Count correctly: check every number and index against the props."""
    if mistakes:
        prompt += "\n\nYour last answer could not be used:\n" + "\n".join(f"- {m}" for m in mistakes) + "\nAvoid these mistakes."
    beat = lambda a: obj(action={"const": a["name"]}, line=one_of(line["id"] for line in lines), word=text(24), params=simple(a["params_schema"]) if a["params_schema"].get("properties") else obj())
    fields = {} if running else {"props": simple(component["props_schema"])}
    if component["id"] == "diagram.table":  # One row compares nothing.
        fields.get("props", {}).get("properties", {}).get("rows", {})["minItems"] = 2
    fields["beats"] = many({"anyOf": [beat(a) for a in actions]}, 1, 6)
    answer = tidy(component["id"], ask("illustrator", prompt, obj(**fields), "You fill in exact data for technical diagrams. You never invent actions or parameters."))
    if not running:
        wrong = doubts(component["id"], answer["props"], component["example"]["props"], f"{said} {chunk['visual_concept']}", as_text(sheet) if sheet else "")
        if wrong:
            raise ProviderError(" ".join(wrong))
    by_id, beats, last = {line["id"]: line for line in lines}, [], (0, -1)
    order = [line["id"] for line in lines]
    for each in answer["beats"]:
        word = find_word(by_id[each["line"]], each["word"])
        place = (order.index(each["line"]), word if word is not None else 0)
        place = max(place, last)  # Beats stay in the order they were given, which is the one that makes sense.
        last = place
        out = {"at": {"ref": order[place[0]], "edge": "start", "word": place[1]}, "action": each["action"]}
        if each.get("params"):
            out["params"] = each["params"]
        beats.append(out)
    props = copy.deepcopy(running["props"]) if running else answer["props"]
    return mend({"id": running["id"] if running else "v_" + chunk["id"], "component": component["id"], "surface": "main_monitor#screen", "props": props, "beats": beats}, running)


def big_words(chunk, lines, terms):
    """A picture that needs no model and cannot fail: the most important words of the chunk, as they are said."""
    choice = []
    for line in lines:
        words = line["text"].split()
        key = key_word(line, terms)
        if key is not None and len(clean_word(words[key])) <= 14:
            choice.append((line["id"], key, clean_word(words[key]).upper()))
    different = list({word: (line, at, word) for line, at, word in reversed(choice)}.values())[::-1] or [(lines[0]["id"], 0, clean_word(lines[0]["text"].split()[0]).upper()[:14])]
    picked = different[:1] + different[-1:] if len(different) > 1 else different
    picked[0] = (lines[0]["id"], 0, picked[0][2])  # The first is there from the start, so that the picture is never empty.
    return {"id": "v_" + chunk["id"], "component": "text", "surface": "main_monitor#screen", "props": {"lines": [{"text": word, "color": color} for (_, _, word), color in zip(picked, ("white", "yellow"))]},
            "beats": [{"at": {"ref": line, "edge": "start", "word": at}, "action": "pop", "params": {"line": i}} for i, (line, at, _) in enumerate(picked, 1)]}


WEAK = set("about after again also always because before being could doing every everything exactly from have here into just like make makes maybe more much must needs never only other really should some something still such takes than that their them then there these they thing things this those very want wants what when where which while will with without would your yours you're it's don't isn't can't octavius balthazar".split())


def clean_word(word):
    return word.strip(".,!?;:\"'()").removesuffix("'s")


def key_word(line, terms):
    """The word of a line that captions show in yellow: a term of the lesson, or a number, or the longest word that means something."""
    words = [clean_word(w).lower() for w in line["text"].split()]
    for i, word in enumerate(words):
        if len(word) > 2 and word not in WEAK and (word in terms or word.rstrip("s") in terms):
            return i
    good = [(len(word), -i) for i, word in enumerate(words) if len(word) >= 4 and word not in WEAK]
    return -max(good)[1] if good else None


def terms_of(sheet):
    return {part.rstrip("s") for concept in sheet["concepts"] for part in re.findall(r"[a-z]{3,}", concept["term"].lower()) if part not in WEAK}

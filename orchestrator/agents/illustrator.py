"""Decides what is shown while the characters talk: one clear thing for each chunk.

The model only names the thing, what happens to it and at which word. pipeline/scene_planning.py finds its drawing and
pipeline/showing.py puts it into the picture. Lessons about programming may also have a few technical pictures.

What a component is and can do comes from the capability manifest, so a new component of the engine can be used here
without a change. Only its use is explained in USES, and sizes are left to the storyboard compiler.
"""
import copy, json, re

from ..documents import slug
from ..feedback import block
from ..pictures import places
from ..pipeline.pace import WORDS_PER_SECOND
from ..providers import ProviderError
from . import infographics, many, obj, one_of, text
from .doubts import doubts, numbers
from .mend import mend
from .researcher import as_text
from .subject import programming

USES = {
    "scene": "one large, clear drawing of a thing, or of two things side by side",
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


SCENE = {"id": "scene", "description": "One clear thing.", "props_schema": obj(), "actions": [{"name": "appear"}], "example": {"props": {}}}
HAPPENS = {  # What the model may let happen, in its words, and the action of the engine.
    "pops up": "appear", "falls in": "fall_in", "shakes": "shake", "grows": "grow", "explodes": "burst", "goes to the other one": "fly_to", "is wrong, crossed out": "cross_out", "is right, ticked": "tick"}
TECHNICAL = 2  # So many pictures of a video may be code, diagrams or charts, and one more for every 8 parts after the first 12.
AT_ONCE = 12  # So many parts are planned in one answer. A video of about a minute never has more.
WORDS = 1  # So many may be only huge words.


def estimate(line):
    return round(len(line["text"].split()) / WORDS_PER_SECOND * 1000) + 100


def split(lines, ideal=6):
    """Cuts the lines into chunks of about 6 seconds. Each begins with something that Octavius explains, because the picture is
    seen while he talks, and ends with Balthazar's answer. If only one talks, each begins with a new scene where it can."""
    alone = len({line["speaker"] for line in lines}) == 1
    new = [i == 0 or line.get("scene") != lines[i - 1].get("scene") or alone and "scene" not in line or line["speaker"] == "octopus" and (lines[i - 1]["speaker"] == "balthazar" or "gauge" in line) for i, line in enumerate(lines)]
    lengths, count, best = [estimate(line) for line in lines], len(lines), {(0, 0): (0.0, [])}
    usual = round(sum(lengths) / 1000 / ideal)
    least, most = min(5, max(2, usual)), max(12, usual + 2)
    for chunks in range(1, most + 1):
        for end in range(1, count + 1):
            for begin in range(max(chunks - 1, end - 14), end):
                if (chunks - 1, begin) not in best:
                    continue
                seconds = sum(lengths[begin:end]) / 1000
                cost = (seconds - ideal) ** 2 + (30 * (seconds - 10) if seconds > 10 else 0) + (30 * (3 - seconds) if seconds < 3 else 0) + (0 if new[begin] else 12) + (0 if alone or any(line["speaker"] == "octopus" for line in lines[begin:end]) else 60) + 60 * sum("gauge" in line for line in lines[begin + 1:end])
                total = best[chunks - 1, begin][0] + cost
                if (chunks, end) not in best or total < best[chunks, end][0]:
                    best[chunks, end] = (total, best[chunks - 1, begin][1] + [(begin, end)])
    options = [best[c, count] for c in range(min(least, count), most + 1) if (c, count) in best]
    return [lines[a:b] for a, b in min(options, key=lambda o: o[0])[1]]


def available(components):
    """The manifest's components that a chunk can be built on, and big words."""
    known = {c["id"]: c for c in components if c["actions"] and c["id"] in USES}
    return {"scene": SCENE, **{name: known[name] for name in USES if name in known}, "text": TEXT}


def concepts(ask, sheet, script, components, idea=None, cast="both", cards=True, pictures=()):
    """story_chunks.json: which lines belong together, and what each part shows. `idea` is the writer's plan of the story, `cards`
    tells whether infographics fit, and `pictures` are the names of a person's own pictures that are about this."""
    parts, choices = split(script["lines"], 4.5 if cast == "narrator" else 6), available(components)
    technical = programming(sheet["topic"])
    kinds = choices if technical else {"scene": choices["scene"]}
    answer = []
    for begin in range(0, len(parts), AT_ONCE):
        answer += shows(ask, sheet, parts[begin:begin + AT_ONCE], kinds, idea, cast=cast, pictures=pictures)
    explained = infographics.design(ask, sheet, script, parts, idea) if cards else {}
    answer = [{**plan, "kind": "scene"} if place in explained else plan for place, plan in enumerate(answer)]
    plans = sober(answer, parts, as_text(sheet))
    chunks = []
    for number, (part, plan) in enumerate(zip(parts, plans), 1):
        kind, info = plan["kind"], explained.get(number - 1)
        chunks.append({"id": f"chunk_{number:02}", "line_ids": [line["id"] for line in part], "estimated_duration_ms": max(1000, min(15000, sum(map(estimate, part)))), "visual_concept": infographics.in_words(info) if info else in_words(plan),
                       "preset": "concept_stage", "camera_note": "new picture", "required_assets": [], "required_components": [kind], "transition": "zoom_through" if number == 2 else "wipe_left" if number % 3 == 0 else "cut",
                       **({"shows": {key: value for key, value in plan.items() if key != "kind"}} if kind == "scene" else {}), **({"info": info} if info else {})})
    return {"schema_version": "1.0", "kind": "story_chunks", "script_revision": script["revision"], "chunks": chunks}


def in_words(plan):
    """What a part shows, for people and for the other pictures."""
    many_of = f"{plan['how_many']:,} times " if plan["how_many"] > 1 else ""
    return f"{many_of}{plan['what']}" + (f", and {plan['beside']}" if plan["beside"] else "") + f". It {plan['happens']}." + (" Balthazar is there." if plan["balthazar"] else "")


def shows(ask, sheet, parts, kinds, idea=None, mistakes=(), last=None, cast="both", pictures=()):
    """What each part shows, in words. `mistakes` are what was wrong with an earlier answer."""
    both, him = cast == "both", cast in ("both", "balthazar")
    def spoken(line):
        gauge = line.get("gauge")
        return f"  {line['speaker'].upper()}: {line['text']}" + (f" [on screen: {gauge['clock']}, {gauge['count']:,} {gauge['unit']}]" if gauge else "")

    listing = "\n\n".join(f"Part {i}:\n" + "\n".join(map(spoken, part)) for i, part in enumerate(parts, 1))
    choice = "" if len(kinds) == 1 else f"""
- kind: "scene" for nearly all parts. Another kind only where the viewer has to see the real thing, such as the line of code that is wrong, or the line that is right: at most {TECHNICAL} parts. The kinds are:
{chr(10).join(f"    - {name}: {USES[name]}" for name in kinds)}"""
    prompt = f"""Choose the pictures of a short animated video. {"While Octavius talks, one large drawing fills the screen. While Balthazar answers, his face is seen." if both else "While somebody talks, one large drawing after the other fills the screen."}

The topic: {sheet['topic']}

The facts:
{as_text(sheet)}
{f"What the viewer has to know at the end: {idea['answer']}" if idea and idea.get("answer") else ""}
{"The real things that it is about: " + ", ".join(step["thing"] for step in idea["steps"] if "thing" in step) + "." if idea and any("thing" in step for step in idea["steps"]) else ""}

The script, in {len(parts)} parts:
{listing}

Rules:
- One clear thing in each picture. A viewer without sound sees at once what is talked about.
- Show the real thing itself. If the part is about pistons, show a piston. If it is about the whole engine, show the engine.
- A comparison from everyday life is welcome where it helps to understand, but only after the real thing was seen, and never more than two in the video.{" For example, phishing: Balthazar in a boat, and passwords bite." if him else ""}
{"- There are ready pictures of: " + ", ".join(pictures) + ". Use exactly these names where the part is about them." if pictures else ""}
- Each part shows something else than the part before, or something else happens to it.

For each part:{choice}
- what: the thing to see, as you would order the drawing: one to three words, a solid thing with a shape, such as "V8 engine", "crankshaft", "heart" or "banknote". Never an idea or a layout such as power, V-shape or danger: then take the thing that has it.
- how_many: 1 for nearly all, also for a thing that has many parts. The exact number where the number is the point, such as 8 for eight cylinders. A large number for a heap that buries everything.
- beside: a second thing, only if the part compares two things or something goes from one to the other. Else empty.
- label: what is written under the thing: its name or the one number that counts, at most 14 letters. beside_label: the same for the second thing, else empty.
- happens: what the thing does.
- moment: the word that is spoken when it happens, copied from what Octavius says in this part.
{"- balthazar: true only if he himself does something with the thing in a comparison. Then he stands beside it in place. Else false." + chr(10) + '- place: where that is. "stage" if balthazar is false.' if him else ""}"""
    if mistakes:
        prompt += block(mistakes, last)
    fields = dict(what=text(40), how_many={"type": "integer", "minimum": 1, "maximum": 1000000000}, beside=text(40, 0), label=text(14, 0), beside_label=text(14, 0), happens=one_of(HAPPENS), moment=text(24), balthazar={"type": "boolean"}, place=one_of(places.PLACES))
    if not him:
        del fields["balthazar"], fields["place"]
    if len(kinds) > 1:
        fields = {"kind": one_of(kinds), **fields}
    found = ask("animation director", prompt, obj(parts=many(obj(**fields), len(parts), len(parts))), "You make difficult things clear with one simple picture at a time.", think=True)
    return [{"kind": "scene", "balthazar": False, "place": "stage", **each} for each in found["parts"]]


def sober(plans, parts, facts):
    """Turns pictures into scenes where the director took too many technical ones, or a chart that has nothing to compare."""
    out, technical, words, allowed = [], 0, 0, TECHNICAL + max(0, len(plans) - 12) // 8
    for part, plan in zip(parts, plans):
        kind = plan["kind"]
        if kind == "diagram.chart" and len(numbers(" ".join(line["text"] for line in part) + " " + facts)) < 2:
            kind = "scene"
        if kind == "text":
            words += 1
            kind = kind if words <= WORDS else "scene"
        elif kind != "scene":
            technical += 1
            kind = kind if technical <= allowed else "scene"
        out.append({**plan, "kind": kind})
    return out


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


def picture(ask, component, chunk, lines, running=None, mistakes=(), sheet=None, last_answer=None):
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
        prompt += block(mistakes, last_answer)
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


WEAK = set("the and for not but our are was his her its who how why all any can has had one two about after again also always because before being could doing every everything exactly from have here into just like make makes maybe more much must needs never only other really should some something still such takes than that their them then there these they thing things this those very want wants what when where which while will with without would your yours you're it's don't isn't can't octavius balthazar".split())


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

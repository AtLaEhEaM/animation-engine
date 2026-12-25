"""Writes documentation/reference and documentation/cookbook from the engine's capability manifest and the examples.

Usage: python tools/gen_docs.py <animator>            writes the files
       python tools/gen_docs.py <animator> --check    fails if they are out of date
"""
import json, subprocess, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
NOTE = "<!-- Written by tools/gen_docs.py. Do not edit: change the engine or the examples and run it again. -->\n\n"

# Each recipe shows parts of an example project, read from its files. A name that no longer exists is an error.
RECIPES = [
    ("character_walk", "Make a character walk or run", "character_demo", ["balthazar"], [], ["b_run_in"],
     "`run_to` and `walk_to` go to a mark of the environment or to a position. The engine works out the steps, so feet do not slide. Choose a duration that gives a natural speed, or `project validate` warns with `W_UNNATURAL_SPEED`. Each step emits the event `footstep`, which `audio_mix.event_sounds` can turn into a sound."),
    ("character_talk", "Make a character talk", "character_demo", [], ["dialogue"], ["b_talk_1", "b_excited", "b_gesture"],
     "A line needs a WAV file and an alignment with the time of every word. `tools/make_voices.py` makes both from the line's text. `talk` moves the mouth: start it with the line and give it the same length. `express` and `gesture` use other channels, so they can run at the same time."),
    ("camera_transition", "Move the camera, and go from shot to shot", "visuals_demo", [], ["shots"], ["c02_focus", "c06_dramatic_zoom", "c22_follow"],
     "Every shot starts from its preset. Camera clips change it within the shot and must end with it. A transition runs in the first moments of the new shot, so the cut itself stays on its beat."),
    ("displaying_code", "Show code", "visuals_demo", ["search", "code"], [], ["c01_reveal_lines", "c03_highlight_lines", "c04_replace_lines"],
     "Put a `code.window` on the main monitor or on the concept stage. Lines are numbered from 1. Lines that a reveal names are hidden until then."),
    ("memory_diagram", "Build a memory diagram and animate a pointer", "pointer_demo", ["memory_diagram"], [], ["m_variable", "m_alloc", "m_connect", "m_deref"],
     "The component knows what is alive. A variable must exist before it can point to something, and following a pointer to a freed block is an error unless `allow_invalid` says that the mistake is the point. Taking start times from spoken words keeps picture and voice together."),
    ("sorting", "Show a sorting algorithm", "visuals_demo", ["sorting"], [], ["c14_compare", "c15_swap", "c16_insert"],
     "Cells are numbered from 0, and an index means the cell that is there at that moment: after a swap, the same index is another value."),
    ("captions", "Show captions, with or without voices", "memory_leak", ["caption"], [], ["caption_text_01", "caption_text_02", "caption_text_03"],
     "One text on the layer `overlay` is enough for all captions. It starts as a space, and a `set` clip on its `text` changes the words. With voices, start each clip from a spoken word, as here. Without voices, give `start_ms` instead of `start_ref`, and leave about a second for every three words. List every stage it is needed on. These captions are part of the picture; the files `video.srt` and `video.vtt` come from the dialogue."),
    ("vertical_video", "Make a vertical video", "vertical_demo", [], ["canvas", "shots"], [],
     "Set the canvas to 1080 x 1920. The environments have a layout for it with the same names of marks and monitors. `project create --template vertical` starts from one."),
    ("complete_video", "Make a complete video", "memory_leak", ["caption"], ["music", "sfx", "dialogue"], ["caption_text_01", "caption_text_02"],
     "This project is a finished 52-second lesson with voices, music, sound effects and captions. It cuts on the beat of the music, 120 beats per minute, so shots start at multiples of 500 ms. Captions are one text object on the layer `overlay`, whose words change with the voice, with an edge that keeps them readable on any picture."),
]


def ask(program, *arguments):
    done = subprocess.run([program, "--home", str(ROOT), "--renderer", "cpu", *arguments], capture_output=True)
    if done.returncode:
        sys.exit(done.stdout.decode())
    return json.loads(done.stdout)["data"]


def plain(value):
    """JSON for a reader: 24.0 is 24."""
    if isinstance(value, float) and value.is_integer():
        return int(value)
    if isinstance(value, list):
        return [plain(item) for item in value]
    return {key: plain(item) for key, item in value.items()} if isinstance(value, dict) else value


def code(value):
    return "`" + json.dumps(plain(value), ensure_ascii=False) + "`"


def block(value):
    """One line per item, or per field if that would be too long."""
    text = json.dumps(plain(value), ensure_ascii=False)
    return "```json\n" + (text if len(text) <= 150 else json.dumps(plain(value), ensure_ascii=False, indent=2)) + "\n```\n"


def cell(text):
    return str(text).replace("|", "\\|").replace("\n", " ")


def table(head, rows):
    return "".join("| " + " | ".join(map(cell, row)) + " |\n" for row in [head, ["---"] * len(head), *rows]) + "\n"


def kind_of(schema):
    if "enum" in schema:
        return ", ".join(code(value) for value in schema["enum"])
    if "const" in schema:
        return code(schema["const"])
    for group in ("oneOf", "anyOf"):
        if group in schema:
            return " or ".join(kind_of(each) for each in schema[group])
    kind = schema.get("type", "any value")
    if kind == "array":
        inner = kind_of(schema["items"]) if schema.get("items") else "any value"
        kind = "[x, y]" if schema.get("maxItems") == 2 == schema.get("minItems") and inner == "number" else f"list of {inner}"
    if kind == "object" and schema.get("properties"):
        required = schema.get("required", [])
        kind = "object with " + ", ".join(f"`{name}`" + ("" if name in required else "?") + f" ({kind_of(each)})" for name, each in schema["properties"].items())
    low, high = plain(schema.get("minimum", schema.get("exclusiveMinimum"))), plain(schema.get("maximum"))
    if low is not None and high is not None:
        kind += f", {'above ' if 'exclusiveMinimum' in schema else ''}{low} to {high}"
    elif low is not None:
        kind += f", from {low}"
    elif high is not None:
        kind += f", up to {high}"
    return kind


def params(schema):
    if not schema.get("properties"):
        return "No parameters.\n\n"
    required = schema.get("required", [])
    rows = [[f"`{name}`", kind_of(each), "needed" if name in required else code(each["default"]) if "default" in each else "", each.get("description", "")] for name, each in schema["properties"].items()]
    return table(["Name", "Value", "Default", "Meaning"], rows)


def properties(items):
    rows = []
    for item in items:
        limits = [str(plain(item[key])) if key in item else "" for key in ("minimum", "maximum")]
        kind = item["type"] + (f", {limits[0] or 'any'} to {limits[1] or 'any'}" if any(limits) else "")
        if "allowed_values" in item:
            kind = ", ".join(code(value) for value in item["allowed_values"])
        rows.append([f"`{item['path']}`", kind, code(item["default"]) if "default" in item else "", item["description"] + (f" In {item['unit']}." if "unit" in item else "")])
    return table(["Property", "Value", "Default", "Meaning"], rows)


def named(items):
    return table(["ID", "Meaning"], [[f"`{item['id']}`", item["description"]] for item in items])


def action(item, level="##", show_example=True):
    title = f"`{item['name']}`" + (f" ({', '.join(item['applies_to'])})" if item.get("twice") else "")
    out = f"{level} {title}\n\n{item['description']}\n\n"
    if item["channels"]:
        out += "Who: " + ", ".join(item["applies_to"]) + ". Channels: " + ", ".join(f"`{c}`" for c in item["channels"]) + ".\n\n"
    if item["events"]:
        out += "Events: " + ", ".join(f"`{e}`" for e in item["events"]) + ".\n\n"
    return out + params(item["params_schema"]) + (block(item["example"]) + "\n" if show_example else "")


def reference(program):
    manifest = ask(program, "capabilities")
    pages = {}

    text = "# Operations\n\nOn the command line, through `animator serve` (by name) and, where there is a tool, through MCP. Every answer is the envelope of `result.schema.json`.\n\n"
    text += table(["Operation", "Command", "MCP tool", "Access"], [[f"[`{o['name']}`](#{o['name'].replace('.', '')})", f"`{o['cli']}`", f"`{o['mcp_tool']}`" if "mcp_tool" in o else "", o["access"]] for o in manifest["operations"]])
    for o in manifest["operations"]:
        text += f"## `{o['name']}`\n\n{o['description']}\n\n`{o['cli']}`\n\n" + params(o["params_schema"]) + f"Example: {code(o['example'])}\n\n"
        fields = o["result_schema"].get("properties", {})
        about = [[f"`{name}`", kind_of(each), each.get("description", "")] for name, each in fields.items() if "description" in each]
        if "description" in o["result_schema"]:
            text += o["result_schema"]["description"] + "\n\n"
        if about:
            text += "In the answer's `data`:\n\n" + table(["Field", "Value", "Meaning"], about)
    pages["operations"] = text

    text = "# Actions of the characters and the camera\n\nClips of the type `action` in the timeline. Two actions of one character may overlap only if they use different channels. Arms and tentacles that an action moves only for show give way to other actions. The actions of technical visuals are in [components](components.md).\n\n"
    for c in manifest["characters"]:
        places = lambda key: ", ".join(f"`{name}`" for name in c[key])
        text += f"**{c['id']}** has the expressions {places('expressions')}" + (f", the moods {places('moods')}" if c["moods"] else "") + f", and the places {places('anchors')}, written `{c['id']}#{c['anchors'][0]}`.\n\n"
    names = [item["name"] for item in manifest["actions"]]
    for item in manifest["actions"]:
        item["twice"] = names.count(item["name"]) > 1
    text += "".join(action(item) for item in sorted(manifest["actions"], key=lambda item: ("camera" in item["applies_to"], item["name"])))
    pages["actions"] = text

    text = "# Technical visuals\n\nObjects of the type `component` in the project. Their parts are written `object#part`; arrows, pointing and the camera can use them. Every example works after the ones before it.\n\n"
    text += table(["Component", "What it shows"], [[f"[`{c['id']}`](#{c['id'].replace('.', '')})", c["description"]] for c in manifest["components"]])
    for c in manifest["components"]:
        text += f"## `{c['id']}`\n\n{c['description']}\n\n" + (("Parts: " + ", ".join(f"`{p}`" for p in c["parts"]) + ".\n\n") if c["parts"] else "") + "Fields of `props`:\n\n" + params(c["props_schema"]) + block(c["example"]) + "\n"
        text += "".join(action(item, "###") for item in c["actions"])
    pages["components"] = text

    text = "# Objects and their properties\n\nWhat tweens, keyframes, sets and presets can change. A value stays after its clip has ended.\n\n"
    shared = None
    for t in manifest["object_types"]:
        text += f"## `{t['type']}`\n\n{t['description']}\n\n"
        own = t["properties"]
        if t["type"] != "camera":
            if shared is None:
                shared = {p["path"] for p in next(o for o in manifest["object_types"] if o["type"] == "group")["properties"]}
                text = text.replace("## `sprite`", "## All objects\n\n" + properties([p for p in own if p["path"] in shared]) + "## `sprite`")
            own = [p for p in own if p["path"] not in shared]
        if t["type"] == "character":
            for c in manifest["characters"]:
                text += f"### {c['id']}\n\n" + properties([p for p in c["properties"] if p["path"] not in shared]) + f"Its parts have one property, `rotation`, and are written like `{c['id']}#{c['parts'][0]}`: " + ", ".join(f"`{p}`" for p in c["parts"]) + ".\n\n"
        elif own:
            text += properties(own)
        if "example" in t:
            text += block(t["example"]) + "\n"
    pages["properties"] = text

    text = "# Effects, transitions, easing and styles\n\n## Effects\n\nClips of the type `effect`.\n\n"
    for e in manifest["effects"]:
        text += f"### `{e['id']}`\n\n{e['description']}" + (" It needs a target." if e["needs_target"] else "") + "\n\n" + params(e["params_schema"]) + block(e["example"]) + "\n"
    for title, key in (("Transitions", "transitions"), ("Easing", "easings"), ("Interpolation", "interpolations"), ("Text styles", "text_styles")):
        text += f"## {title}\n\n" + named(manifest[key])
    text += "## Export profiles\n\n" + table(["ID", "Size", "Meaning"], [[f"`{p['id']}`", f"{p['width']} x {p['height']}", p["description"]] for p in manifest["export_profiles"]])
    pages["effects"] = text

    text = "# Environments\n\nPositions are in world units, which are pixels of the canvas. The origin is top left and y goes down. A box is x, y, width, height. Content on a monitor has the slot, such as `main_monitor#screen`, as its `parent` and coordinates of its own from the top left of the screen.\n\n"
    for e in ask(program, "scene", "list")["environments"]:
        text += f"## `{e['id']}`\n\n{e['title']}. Layers from back to front: " + ", ".join(f"`{layer}`" for layer in e["layers"]) + ".\n\n"
        for name, layout in e["layouts"].items():
            text += f"### {e['id']}, {name}, {layout['canvas'][0]} x {layout['canvas'][1]}\n\n"
            text += table(["Mark", "Position"], [[f"`{mark}`", code(at)] for mark, at in layout["marks"].items()])
            text += table(["Camera preset", "Centre", "Zoom"], [[f"`{p['preset']}`", code(p["center"]) if "center" in p else f"the subject's `{p['subject_anchor']}`", plain(p["zoom"])] for p in layout["camera_presets"]])
            text += table(["Object", "Layer", "Box", "Slot and its size"], [[f"`{o['id']}`", f"`{o['layer']}`", code(o["box"]), f"`{o['slot']}` {code(o['slot_size'])}" if "slot" in o else ""] for o in layout["objects"]])
    pages["scenes"] = text

    rows = [[f"`{a['id']}`", a["version"], a["type"], f"{a['duration_ms']} ms" if "duration_ms" in a else f"{plain(a['width'] * a['scale'] / a.get('frames', {}).get('columns', 1))} x {plain(a['height'] * a['scale'] / a.get('frames', {}).get('rows', 1))} units", ", ".join(a.get("tags", []))] for a in ask(program, "assets", "list")["assets"]]
    pages["assets"] = "# The asset library\n\nA project must list every asset it uses under `assets`, with its version.\n\n" + table(["ID", "Version", "Type", "Length or size", "Tags"], rows)

    text = "# Errors and warnings\n\nErrors stop the operation. Warnings do not, but should be read.\n\n"
    pages["errors"] = text + table(["Code", "Meaning", "What to do"], [[f"`{e['code']}`", e["description"], e["suggestion"]] for e in manifest["error_codes"]])
    return {f"reference/{name}.md": NOTE + page.rstrip() + "\n" for name, page in pages.items()}


def cookbook():
    pages = {}
    index = "# Cookbook\n\nEvery recipe is taken from a project in `examples/` that the tests check and draw.\n\n"
    for name, title, example, objects, extras, clips, about in RECIPES:
        folder = ROOT / "examples" / example
        project = json.loads((folder / "project.json").read_text("utf-8"))
        timeline = json.loads((folder / project["timeline"]).read_text("utf-8"))
        index += f"- [{title}]({name}.md)\n"
        text = f"# {title}\n\nFrom [`examples/{example}`](../../examples/{example}/project.json).\n\n{about}\n\n"
        pick = lambda items, wanted: [next(item for item in items if item["id"] == each) for each in wanted]
        if "canvas" in extras:
            text += "In `project.json`:\n\n" + block({"canvas": project["canvas"]}) + "\n"
        if objects:
            text += "Objects in `project.json`:\n\n" + "".join(block(o) + "\n" for o in pick(project["objects"], objects))
        if "shots" in extras:
            text += "Shots in the timeline:\n\n" + "".join(block(s) + "\n" for s in timeline["shots"][:4])
        for kind in ("dialogue", "music", "sfx"):
            if kind in extras:
                text += f"In the timeline, under `audio.{kind}`:\n\n" + block(timeline["audio"][kind][0]) + "\n"
        if clips:
            text += "Clips in the timeline:\n\n" + "".join(block(c) + "\n" for c in pick(timeline["clips"], clips))
        pages[f"cookbook/{name}.md"] = NOTE + text.rstrip() + "\n"
    pages["cookbook/README.md"] = NOTE + index
    return pages


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    pages = reference(sys.argv[1]) | cookbook()
    folder = ROOT / "documentation"
    old = {p.relative_to(folder).as_posix() for part in ("reference", "cookbook") for p in (folder / part).glob("*.md")}
    if "--check" in sys.argv:
        wrong = sorted(old ^ set(pages)) + [name for name in sorted(old & set(pages)) if (folder / name).read_text("utf-8") != pages[name]]
        if wrong:
            sys.exit("Out of date: " + ", ".join(wrong) + ". Run python tools/gen_docs.py <animator>.")
        return print("The reference is up to date.")
    for name in old - set(pages):
        (folder / name).unlink()
    for name, text in pages.items():
        (folder / name).parent.mkdir(parents=True, exist_ok=True)
        (folder / name).write_text(text, encoding="utf-8", newline="\n")
    print(f"Wrote {len(pages)} files.")


if __name__ == "__main__":
    main()

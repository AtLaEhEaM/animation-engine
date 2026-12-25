"""Checks the schemas, templates, sample project and invalid cases against each other.

Usage: python tools/check_specs.py        (needs: pip install jsonschema)

This is the reference behaviour for the engine's own validator. It covers the rules that
need no engine registry; action names, parameters and channels are checked by the engine.
"""
import copy, hashlib, json, re, sys, wave
from pathlib import Path

from jsonschema import Draft7Validator
from referencing import Registry, Resource

ROOT = Path(__file__).resolve().parent.parent
SCHEMAS = {p.name.split(".")[0]: json.loads(p.read_text("utf-8")) for p in (ROOT / "schemas").glob("*.schema.json")}
REGISTRY = Registry().with_resources([(s["$id"], Resource.from_contents(s)) for s in SCHEMAS.values()])
TEMPLATES = {p.stem: json.loads(p.read_text("utf-8")) for p in (ROOT / "templates/scenes").glob("*.json")}
COLOR = re.compile(r"^#[0-9A-Fa-f]{6}([0-9A-Fa-f]{2})?$")


def structural(doc):
    if str(doc.get("schema_version", "")).split(".")[0] != "1":
        return [("E_SCHEMA_VERSION", "/schema_version")]
    validator = Draft7Validator(SCHEMAS[doc["kind"]], registry=REGISTRY)
    return [("E_SCHEMA", "/" + "/".join(map(str, e.absolute_path)) + ": " + e.message[:120]) for e in validator.iter_errors(doc)]


def semantic(project, timeline, folder):
    errors = []
    add = lambda code, where: errors.append((code, where))

    # Names
    layout = ".portrait" if project["canvas"]["height"] > project["canvas"]["width"] else ""
    stages = {s["id"]: TEMPLATES.get(s["environment"] + layout) for s in project["stages"]}
    for stage, template in stages.items():
        if template is None:
            add("E_REF_UNKNOWN", f"environment of stage {stage}")
    stages = {k: v for k, v in stages.items() if v}
    environment_objects = {o["id"]: o for t in stages.values() for o in t["objects"]}
    known = set(environment_objects) | {"camera"}
    for item in project["objects"]:
        if item["id"] in known:
            add("E_ID_DUPLICATE", item["id"])
        known.add(item["id"])
    for item in project["objects"]:
        parent = item.get("parent")
        if parent:
            name, _, part = parent.partition("#")
            is_slot = name in environment_objects and part == "screen" and "screen" in environment_objects[name]
            if name not in known or (name in environment_objects and not is_slot):
                add("E_REF_UNKNOWN", f"parent of {item['id']}")
        mark = item.get("transform", {}).get("mark")
        for stage in item.get("stages", []):
            if stage not in stages:
                add("E_REF_UNKNOWN", f"stage {stage} of {item['id']}")
            elif mark and mark not in {m["id"] for m in stages[stage]["marks"]}:
                add("E_REF_UNKNOWN", f"mark {mark} of {item['id']}")

    # Times
    dialogue = timeline["audio"]["dialogue"]
    items = {}
    for item in timeline["shots"] + timeline["clips"] + dialogue + timeline["audio"]["sfx"] + timeline["audio"]["music"]:
        if item["id"] in items:
            add("E_ID_DUPLICATE", item["id"])
        items[item["id"]] = item
    words = {d["id"]: json.loads((folder / d["alignment"]).read_text("utf-8"))["words"] for d in dialogue}

    def length(item):
        return item["keys"][-1]["offset_ms"] if "keys" in item else item.get("duration_ms", 0)

    def start(item, seen=()):
        if "start_ms" in item:
            return item["start_ms"]
        ref = item["start_ref"]
        if item["id"] in seen:
            raise RecursionError
        other = items[ref["ref"]]
        base = start(other, seen + (item["id"],))
        if "word" in ref:
            word = words[other["id"]][ref["word"]]
            base += word["start_ms" if ref["edge"] == "start" else "end_ms"]
        elif ref["edge"] == "end":
            base += length(other)
        return base + ref.get("offset_ms", 0)

    at = {}
    for item in items.values():
        try:
            at[item["id"]] = start(item)
        except RecursionError:
            add("E_TIME_REF_CYCLE", item["id"])
        except (KeyError, IndexError):
            add("E_REF_UNKNOWN", f"start_ref of {item['id']}")
    if len(at) < len(items):
        return errors

    total = timeline["duration_ms"]
    edges = [0] + [c["end_ms"] for c in timeline["chunks"]]
    if [c["start_ms"] for c in timeline["chunks"]] != edges[:-1] or edges[-1] != total:
        add("E_CHUNK_COVERAGE", "chunks")
    shot_times = [at[s["id"]] for s in timeline["shots"]]
    if shot_times[0] != 0 or any(b <= a for a, b in zip(shot_times, shot_times[1:])) or shot_times[-1] >= total:
        add("E_SHOT_COVERAGE", "shots")
    for shot in timeline["shots"]:
        if shot["stage"] not in stages:
            add("E_REF_UNKNOWN", f"stage of {shot['id']}")
        elif shot["preset"] not in {f["preset"] for f in stages[shot["stage"]]["framings"]}:
            add("E_PRESET_STAGE_MISMATCH", shot["id"])
    busy = {}
    for clip in timeline["clips"]:
        begin, end = at[clip["id"]], at[clip["id"]] + length(clip)
        if begin < 0 or end > total:
            add("E_CLIP_OUT_OF_RANGE", clip["id"])
        if "target" in clip and clip["target"].partition("#")[0] not in known:
            add("E_REF_UNKNOWN", f"target of {clip['id']}")
        if clip["type"] in ("tween", "keyframes"):
            busy.setdefault((clip["target"], clip["property"]), []).append((begin, end, clip["id"]))
        if clip["type"] == "tween" and clip["property"].endswith("color"):
            for key in ("from", "to"):
                if key in clip and not (isinstance(clip[key], str) and COLOR.match(clip[key])):
                    add("E_VALUE_TYPE", f"{clip['id']}/{key}")
    for spans in busy.values():
        spans.sort()
        for (_, end, _), (begin, _, name) in zip(spans, spans[1:]):
            if begin < end:
                add("E_CLIP_OVERLAP", name)

    # Audio
    spans = sorted((at[d["id"]], at[d["id"]] + d["duration_ms"], d["id"]) for d in dialogue)
    for (_, end, _), (begin, _, name) in zip(spans, spans[1:]):
        if begin < end:
            add("E_DIALOGUE_OVERLAP", name)
    for line in dialogue:
        with wave.open(str(folder / line["audio"])) as audio:
            real = audio.getnframes() * 1000 / audio.getframerate()
            samples = audio.readframes(audio.getnframes())
        if abs(real - line["duration_ms"]) > 1:
            add("E_AUDIO_DURATION", line["id"])
        alignment = json.loads((folder / line["alignment"]).read_text("utf-8"))
        if hashlib.sha256(samples).hexdigest() != alignment["audio_sha256"]:
            add("E_ASSET_HASH", line["id"])
    return errors


def check(project, timeline, folder):
    return structural(project) + structural(timeline) or semantic(project, timeline, folder)


def edit(doc, case):
    *path, last = case["pointer"].strip("/").split("/")
    for key in path:
        doc = doc[int(key) if isinstance(doc, list) else key]
    if isinstance(doc, list):
        doc[int(last):int(last) + (case["op"] == "replace")] = [case["value"]]
    else:
        doc[last] = case["value"]


def main():
    failures = 0

    def report(name, passed, detail=""):
        nonlocal failures
        failures += not passed
        print(("ok    " if passed else "FAIL  ") + name + (f"  {detail}" if not passed else ""))

    for name, schema in sorted(SCHEMAS.items()):
        try:
            Draft7Validator.check_schema(schema)
            report(f"schema {name}", True)
        except Exception as error:
            report(f"schema {name}", False, str(error)[:200])
    documents = [ROOT / "config.example.json", *(ROOT / "templates").rglob("*.json"), *(ROOT / "examples").rglob("*.json")]
    documents = [path for path in documents if ".animator" not in path.parts]
    for path in documents:
        errors = structural(json.loads(path.read_text("utf-8")))
        report(f"file {path.relative_to(ROOT).as_posix()}", not errors, str(errors[:3]))

    suite = json.loads((ROOT / "tests/invalid_cases.json").read_text("utf-8"))
    folder = ROOT / suite["base"]
    project = json.loads((folder / "project.json").read_text("utf-8"))
    timeline = json.loads((folder / project["timeline"]).read_text("utf-8"))
    errors = check(project, timeline, folder)
    report("sample project is valid", not errors, str(errors))
    for case in suite["cases"]:
        docs = {"project.json": copy.deepcopy(project), project["timeline"]: copy.deepcopy(timeline)}
        edit(docs[case["file"]], case)
        codes = {code for code, _ in check(*docs.values(), folder)}
        report(f"rejects: {case['name']}", codes == {case["expect"]}, f"expected {case['expect']}, got {sorted(codes)}")
    print(f"\n{failures} failed" if failures else "\nAll checks passed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())

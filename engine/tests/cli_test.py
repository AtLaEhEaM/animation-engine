"""Runs the real program and checks its output contract (SPEC.md section 10.2).

Usage: python cli_test.py <animator>
"""
import functools, hashlib, json, os, shutil, subprocess, sys, tempfile, zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
PROGRAM = sys.argv[1]


def run(*args, code=0):
    done = subprocess.run([PROGRAM, "--home", str(ROOT), *map(str, args)], capture_output=True, timeout=120)
    assert done.returncode == code, f"{args}: exit {done.returncode}, expected {code}\n{done.stdout.decode()}\n{done.stderr.decode()}"
    result = json.loads(done.stdout.decode("utf-8"))  # Exactly one document.
    required = {"ok", "operation", "api_version", "engine_version", "request_id", "outputs", "warnings", "timing"}
    assert required <= set(result), result
    assert result["ok"] == (code == 0) and ("data" in result) == result["ok"] and ("errors" in result) != result["ok"], result
    try:
        from jsonschema import Draft7Validator
        from referencing import Registry, Resource
    except ImportError:
        return result
    schemas = [json.loads(p.read_text("utf-8")) for p in (ROOT / "schemas").glob("*.schema.json")]
    registry = Registry().with_resources([(s["$id"], Resource.from_contents(s)) for s in schemas])
    envelope = next(s for s in schemas if s["$id"].endswith("/result.schema.json"))
    Draft7Validator(envelope, registry=registry).validate(result)
    if result["ok"]:
        Draft7Validator(result_schemas()[result["operation"]]).validate(result["data"])
    return result


@functools.cache
def result_schemas():
    """The schema of each operation's data, as the engine publishes it."""
    out = subprocess.run([PROGRAM, "--home", str(ROOT), "capabilities", "--section", "operations"], capture_output=True, check=True).stdout
    return {o["name"]: o["result_schema"] for o in json.loads(out)["data"]["operations"]}


def first_code(result):
    return result["errors"][0]["code"]


with tempfile.TemporaryDirectory() as temporary:
    work = Path(temporary) / "work space \u0627\u0631\u062f\u0648"  # Spaces and Urdu letters must work.
    project = work / "studio"
    shutil.copytree(ROOT / "examples/studio_frame", project, ignore=shutil.ignore_patterns("previews"))

    assert run("project", "validate", project)["data"]["frames"] == 90

    shown = run("scene", "preview", project, "--at", 1500)
    image = project / shown["outputs"][0]["path"]
    assert image.read_bytes()[:4] == b"\x89PNG" and shown["data"]["shot"] == "medium"
    assert hashlib.sha256(image.read_bytes()).hexdigest() == shown["outputs"][0]["sha256"]
    assert run("scene", "preview", project, "--at", 1500)["data"]["frame_hash"] == shown["data"]["frame_hash"]
    # Where things are: four cells of 210 in a row around x = 960, the same in every profile.
    placed = run("scene", "preview", ROOT / "examples/visuals_demo", "--at", 8100, "--profile", "draft", "--out", "previews/test.png")["data"]["objects"]
    cells = next(each["parts"] for each in placed if each["id"] == "sorting")
    assert [cells[f"cell_{i}"][0] + cells[f"cell_{i}"][2] // 2 for i in range(4)] == [645, 855, 1065, 1275], cells
    assert run("scene", "preview", project, "--profile", "draft", "--out", "small.png")["data"]["width"] == 640

    # Who draws. A machine without a graphics driver must say so and still draw.
    assert shown["data"]["renderer"]["backend"] == "gpu" or shown["warnings"][0]["code"] == "W_NO_GPU", shown
    by_cpu = run("--renderer", "cpu", "scene", "preview", project, "--at", 1500)
    assert by_cpu["data"]["renderer"]["backend"] == "cpu" and by_cpu["warnings"] == []
    assert first_code(run("--renderer", "abacus", "scene", "preview", project, code=2)) == "E_PARAMS"
    has_gpu = subprocess.run([PROGRAM, "--home", str(ROOT), "--renderer", "gpu", "scene", "preview", str(project)], capture_output=True).returncode == 0
    assert has_gpu or not os.environ.get("AE_REQUIRE_GPU"), "no graphics driver"
    if has_gpu:
        report = run("gpu-check", project)["data"]
        assert report["repeatable"] and report["looks_the_same"] and report["renderer"]["backend"] == "gpu", report
    else:
        assert first_code(run("--renderer", "gpu", "scene", "preview", project, code=5)) == "E_GPU"

    moving = work / "moving"
    shutil.copytree(ROOT / "examples/sprite_movement", moving, ignore=shutil.ignore_patterns("previews"))
    times = run("timeline", "resolve", moving)["data"]
    clips = {c["id"]: c for c in times["clips"]}
    assert (clips["ball_back"]["start_ms"], clips["ball_back"]["end_ms"]) == (2900, 4400), clips
    assert [p["id"] for p in clips["chip_in"]["parts"]] == ["chip_in/0", "chip_in/1"]
    assert [(e["name"], e["time_ms"]) for e in times["events"]] == [("chip_landed", 1100), ("counted", 2000), ("ball_arrived", 2500)]
    vertical = work / "vertical"
    shutil.copytree(ROOT / "examples/vertical_demo", vertical, ignore=shutil.ignore_patterns("previews"))
    tall = run("scene", "preview", vertical, "--at", 100, "--profile", "draft")["data"]
    assert (tall["width"], tall["height"]) == (360, 640)
    shutil.rmtree(vertical)
    assert run("timeline", "resolve", ROOT / "examples/pointer_demo")["data"]["shots"][0]["end_ms"] == 4531
    early, late = (run("scene", "preview", moving, "--at", at, "--profile", "draft")["data"] for at in (500, 2000))
    assert early["frame_hash"] != late["frame_hash"] and early["clips_not_drawn"] == []
    shutil.rmtree(moving)

    # What there is
    info = run("info")["data"]
    assert info["capability_sections"]["operations"] == len(info["operations"]) and info["capability_sections"]["components"] == 15
    names = {o["name"] for o in info["operations"]}
    assert {"engine.info", "project.create", "render.final"} <= names and len(names) == 21, names
    assert run("capabilities")["data"]["kind"] == "capabilities"
    window = run("capabilities", "--section", "components", "--id", "code.window")["data"]
    assert list(window) == ["components"] and [c["id"] for c in window["components"]] == ["code.window"]
    wrong = run("capabilities", "--section", "components", "--id", "code.windw", code=4)["errors"][0]
    assert wrong["suggestion"] == 'Use "code.window".', wrong
    assert first_code(run("capabilities", "--id", "code.window", code=2)) == "E_PARAMS"
    assert run("schema", "export", "timeline")["data"]["common"]["title"] == "Shared definitions"
    studio = next(e for e in run("scene", "list")["data"]["environments"] if e["id"] == "technical_studio")
    assert studio["layouts"]["landscape"]["marks"]["left_default"] == [250, 1010] and studio["layouts"]["portrait"]["canvas"] == [1080, 1920]
    assert "set_mood" in [a["name"] for a in run("character", "actions", "octopus")["data"]["actions"]]
    assert {a["type"] for a in run("assets", "list", "--type", "audio_music")["data"]["assets"]} == {"audio_music"}
    assert run("assets", "inspect", "sfx.pop")["data"]["pin"] == {"id": "sfx.pop", "version": 1}

    # Making a project, and all that can be done with it
    for template in ("blank", "lesson", "vertical"):
        made = work / f"My {template} 2"
        created = run("project", "create", made, "--template", template)
        assert created["project_id"] == f"my_{template}_2"
        checked = run("project", "validate", made)
        assert checked["warnings"] == [], checked["warnings"]
    before = (made / "project.json").read_bytes()
    assert first_code(run("project", "create", made, code=6)) == "E_IO" and (made / "project.json").read_bytes() == before
    assert first_code(run("project", "create", work / "other", "--template", "lessn", code=4)) == "E_REF_UNKNOWN"
    assert first_code(run("project", "create", ROOT / "engine" / "video", code=8)) == "E_PATH_FORBIDDEN"
    assert first_code(run("--workspace", made, "project", "create", work / "other", code=8)) == "E_PATH_FORBIDDEN"
    assert first_code(run("--allow", "read,render", "project", "create", work / "other", code=8)) == "E_NOT_PERMITTED"
    assert not (work / "other").exists() and not (ROOT / "engine/video").exists()
    seen = run("project", "inspect", made)["data"]
    assert seen["valid"] and seen["files"] == ["project.json", "timeline/timeline.json"] and seen["renders"] == []
    assert run("timeline", "validate", made / "timeline/timeline.json")["data"]["checked"].startswith("structure only")
    draft = made / "draft.json"
    draft.write_text((made / "timeline/timeline.json").read_text("utf-8").replace('"mark": "left_default"', '"mark": "left_defalt"'), encoding="utf-8")
    run("timeline", "validate", draft)
    assert run("timeline", "validate", draft, "--project", made, code=3)["errors"][0]["suggestion"] == 'Use "left_default".'
    draft.unlink()
    run("project", "migrate", made, work / "newer")
    assert (work / "newer/project.json").read_bytes() == before
    pack = made / run("project", "package", made)["outputs"][0]["path"]
    assert hashlib.sha256(pack.read_bytes()).hexdigest() == run("project", "package", made)["outputs"][0]["sha256"]
    with zipfile.ZipFile(pack) as archive:
        assert archive.testzip() is None
        archive.extractall(work / "unpacked")
    listed = json.loads((work / "unpacked/package.json").read_text("utf-8"))["files"]
    assert all(hashlib.sha256((work / "unpacked" / f["path"]).read_bytes()).hexdigest() == f["sha256"] for f in listed)
    picture = lambda *args: run("--renderer", "cpu", *args, "--at", 1700, "--profile", "draft")["data"]["frame_hash"]
    assert picture("--assets", work / "unpacked/library", "scene", "preview", work / "unpacked") == picture("scene", "preview", made)
    (made / "timeline/timeline.json").write_text((made / "timeline/timeline.json").read_text("utf-8").replace('"run_to"', '"run_two"'), encoding="utf-8")
    broken = run("project", "inspect", made)["data"]
    assert not broken["valid"] and broken["error_count"] == 1, broken
    for folder in work.iterdir():
        if folder != project:
            shutil.rmtree(folder)

    # Bad usage
    assert first_code(run(code=2)) == "E_PARAMS"
    assert first_code(run("project", "destroy", project, code=2)) == "E_PARAMS"
    assert first_code(run("scene", "preview", project, "--at", 3000, code=2)) == "E_PARAMS"
    assert first_code(run("scene", "preview", project, "--at", -1, code=2)) == "E_PARAMS"
    assert first_code(run("scene", "preview", project, "--profile", "huge", code=2)) == "E_PARAMS"
    # Not found, and files
    assert first_code(run("project", "validate", work / "missing", code=4)) == "E_IO"
    assert first_code(run("project", "validate", work, code=6)) == "E_IO"
    # Permissions
    run("--workspace", work, "project", "validate", project)
    assert first_code(run("--workspace", project, "project", "validate", ROOT / "examples/pointer_demo", code=8)) == "E_PATH_FORBIDDEN"
    assert first_code(run("--allow", "read", "scene", "preview", project, code=8)) == "E_NOT_PERMITTED"
    for bad in ("../outside.png", "sub/../../outside.png", str(work / "outside.png"), "picture.exe", "nul.png", "project.json"):
        assert first_code(run("scene", "preview", project, "--out", bad, code=8)) == "E_PATH_FORBIDDEN", bad
    assert sorted(os.listdir(work)) == ["studio"]
    # Validation, with a position in the file
    text = (project / "project.json").read_text("utf-8")
    (project / "project.json").write_text(text.replace('"style": "title"', '"style": "titel"'), encoding="utf-8")
    error = run("project", "validate", project, code=3)["errors"][0]
    assert error["code"] == "E_REF_UNKNOWN" and error["suggestion"] == 'Use "title".' and error["line"] > 1 and error["object_id"] == "monitor_title", error
    (project / "project.json").write_text(text[:-20], encoding="utf-8")
    assert first_code(run("project", "validate", project, code=3)) == "E_JSON_SYNTAX"

print("ok")

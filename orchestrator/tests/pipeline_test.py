"""Runs the whole pipeline with a canned language model and a humming voice.

Usage: python pipeline_test.py <animator>        Videos are left out without FFmpeg, unless AE_REQUIRE_FFMPEG is set.
"""
import copy, io, json, os, re, shutil, subprocess, sys, tempfile, time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
sys.path[0] = str(ROOT)
try:
    import fastapi, httpx, jsonschema, keyring, numpy, psutil
    from PIL import Image, ImageDraw
except ImportError as error:
    assert not os.environ.get("AE_REQUIRE_MCP"), error
    print(f"skipped: {error}")
    sys.exit(0)

from orchestrator import config, control, prompts
from orchestrator.assets import Library
from orchestrator.documents import file_digest, problems, read_json, write_json
from orchestrator.pipeline import pace, qa, stages
from orchestrator.providers.llm import FakeLlm, checked

ANSWERS = read_json(ROOT / "orchestrator/tests/answers.json")
KINDS = read_json(ROOT / "orchestrator/tests/kinds.json")  # Other kinds of video: what was ordered, the answers, and the picture for a word.
EVERY_STAGE = control.STAGES = list(stages.STAGES)


class Studio:
    """A worker of its own, in a folder of its own. `until` leaves out the stages after it."""

    def __init__(self, animator, folder, answers=ANSWERS, until="scene_construction", broken=()):
        made = read_json(ROOT / "config.example.json")
        made["paths"].update(engine=str(Path(animator).resolve()), jobs=str(folder / "jobs"), database=str(folder / "jobs.db"))
        made["research"], made["tts"]["provider"], made["render"]["renderer"], made["approvals"] = {"provider": "none"}, "fake", "cpu", []
        self.config = config.Config(made)
        stages.STAGES[:] = EVERY_STAGE[:[s.id for s in EVERY_STAGE].index(until) + 1]
        self.desk = control.Desk(self.config)
        self.store, self.llm = self.desk.store, FakeLlm(answers, broken)
        self.worker = control.Worker(self.config, self.store, llm=self.llm)

    def __enter__(self):
        assert self.worker.start()
        return self

    def __exit__(self, *_):
        self.worker.stop()
        self.store.close()

    def wait(self, id, state="completed", seconds=600):
        end = time.monotonic() + seconds
        while (job := self.desk.job(id))["state"] in ("queued", "running"):
            assert time.monotonic() < end, "it takes too long"
            time.sleep(0.05)
        assert job["state"] == state, (job["state"], [e["message"] for e in self.store.events(0, id)][-6:], [(e["data"] or {}).get("trace") for e in self.store.events(0, id, severity="error")])
        return job

    def folder(self, id):
        return self.config.jobs / id

    def attempts(self, id, stage):
        return [row["result"] for row in self.store.rows("SELECT result FROM attempts WHERE job = ? AND stage = ? ORDER BY number", id, stage)]

    def asked(self, role):
        return [prompt for r, prompt in self.llm.asked if r == role]


def test_corrections(animator, folder):
    """Mistakes of the model are found and mended, each where it was made."""
    answers = copy.deepcopy(ANSWERS)
    # The first review finds something, the second does not.
    unhappy = copy.deepcopy(answers["script reviewer"][0])
    unhappy["checks"]["accuracy"] = {"notes": "The list has to be sorted.", "passed": False}
    unhappy["required_changes"] = [{"line_id": "line_03", "problem": "Sorting is missing.", "instruction": "Say that the list is sorted."}]
    answers["script reviewer"].insert(0, unhappy)
    # The first draft is far too short.
    short = copy.deepcopy(answers["scriptwriter"][0])
    for step in short["steps"]:
        step["balthazar"]["text"] = step["octopus"]["text"] = "Too short."
    answers["scriptwriter"].insert(0, short)
    # A picture uses a cell that does not exist.
    kind = next(iter(k for k in answers["illustrator"] if k.startswith("memory.array") or k.startswith("diagram")))
    with Studio(animator, folder, answers, broken=["researcher"]) as studio:
        id = studio.desk.submit("Binary search")["id"]
        studio.wait(id)
        assert studio.attempts(id, "research") == ["failed", "completed"]
        assert studio.attempts(id, "script_review") == ["sent_back", "completed"] and studio.attempts(id, "script") == ["completed", "completed"]
        prompts = studio.asked("scriptwriter")
        assert len(prompts) == 2 and "It has only" in prompts[1]
        assert ["Say that the list is sorted." in prompt for prompt in studio.asked("script doctor")] == [True], "only that line is written anew"
        assert studio.store.job(id)["stages"][3]["status"] == "completed" and not problems(studio.store.job(id), "job")
        story = read_json(studio.folder(id) / "script/story_chunks.json")["chunks"]
        assert not problems(read_json(studio.folder(id) / "storyboard/storyboard.json"), "storyboard")
        # A shot of one character shows that one only, and both are there at the end.
        clips = read_json(studio.folder(id) / "timeline/timeline.json")["clips"]
        shown = sorted((c for c in clips if c["type"] == "set" and c["property"] == "visible" and c["target"] in ("balthazar", "octopus")), key=lambda c: c["start_ms"])
        assert shown and {c["target"]: c["value"] for c in shown} == {"balthazar": True, "octopus": True}
        assert len({(c["target"], c["start_ms"]) for c in shown}) == len(shown)
        warned = read_json(studio.folder(id) / "state/stages/research.json")["warnings"]
        assert "language model alone" in warned[0]

        # One chunk anew: its picture is asked for again, the others are not.
        before = len(studio.asked("animation director"))
        chunk = next(c["id"] for c in story if c["required_components"] == ["scene"])
        studio.desk.regenerate(id, chunk, "Fewer boxes, please.")
        studio.wait(id)
        new = studio.asked("animation director")[before:]
        assert len(new) == 1 and "Fewer boxes, please." in new[0], len(new)
        assert studio.attempts(id, "voice") == ["completed"], "nothing before the picture is done again"

        # A change by hand counts, and only what depends on it is done again.
        board = studio.folder(id) / "storyboard/storyboard.json"
        changed = read_json(board)
        changed["screen_title"] = "By hand"
        write_json(board, changed)
        count = len(studio.llm.asked)
        studio.desk.retry(id, "scene_construction")
        studio.wait(id)
        assert "By hand" in (studio.folder(id) / "project.json").read_text("utf-8") and len(studio.llm.asked) == count


def test_changed_prompts(animator, folder):
    """A line that a person adds to a prompt reaches the model in every role, and nothing else changes."""
    before = prompts.file_of
    prompts.file_of = lambda config: folder / "prompts.json"
    try:
        said = {}
        for added in ("", "\nThink of the whales."):
            with Studio(animator, folder / ("changed" if added else "builtin")) as studio:
                if added:
                    for each in prompts.questions():
                        prompts.change(studio.config, each["role"], prompts.as_text(each["system"]), prompts.as_text(each["prompt"]) + added)
                id = studio.desk.submit("Binary search")["id"]
                studio.wait(id)
                assert not [e for e in studio.store.events(0, id, severity="warning") if "changed prompt" in e["message"]]
                said[added] = studio.llm.asked
        old, new = said.values()
        assert len(old) == len(new) > 5 and all(role == other and text.replace(added, "", 1) == first and added in text for (role, first), (other, text) in zip(old, new))
    finally:
        prompts.file_of = before


def test_bad_pictures(animator, folder):
    """A picture that never works is replaced by big words, and the report says so."""
    answers = copy.deepcopy(ANSWERS)
    for kind, answer in answers["illustrator"].items():
        for beat in answer["beats"]:
            for name, value in beat["params"].items():
                if isinstance(value, int):
                    beat["params"][name] = 99
                elif isinstance(value, str) and name in ("id", "node", "from", "to", "pointer", "target"):
                    beat["params"][name] = "nowhere"
    with Studio(animator, folder, answers) as studio:
        for format in ("vertical", "wide"):  # The engine has nothing to say about the big words either.
            id = studio.desk.submit("Binary search", format=format)["id"]
            studio.wait(id)
            seen = studio.worker.runner.engine.do("project.validate", project=str(studio.folder(id)))["warnings"]
            assert not [w for w in seen if w["code"] in qa.PICTURE], (format, seen)
        warned = read_json(studio.folder(id) / "state/stages/visual_planning.json")["warnings"]
        assert any("most important words" in w for w in warned), warned
        assert any("could not be used" in p for p in studio.asked("illustrator")), "the engine's words go back to the model"


def test_limits(animator, folder):
    """What cannot be mended ends the job with the reason."""
    answers = copy.deepcopy(ANSWERS)
    for review in answers["script reviewer"]:
        review["checks"]["accuracy"] = {"notes": "It is wrong.", "passed": False}
    with Studio(animator, folder, answers, until="script_review") as studio:
        id = studio.desk.submit("Binary search")["id"]
        studio.wait(id, "failed")
        assert studio.attempts(id, "script_review") == [*["sent_back"] * 5, "failed"]  # Once with new facts, too.
        assert studio.attempts(id, "research") == ["completed"] * 2 and "It is wrong." in studio.asked("researcher")[1]
        assert "accuracy" in studio.desk.job(id)["stages"][3]["errors"][0]["message"]
        for review in studio.llm.answers["script reviewer"]:
            review["checks"]["accuracy"]["passed"] = True
        studio.desk.retry(id)  # Begins with a new script.
        studio.wait(id)
        assert studio.attempts(id, "script_review")[6:] == ["completed"] and len(studio.attempts(id, "script")) == 7


def test_approvals(animator, folder):
    with Studio(animator, folder, until="visual_planning") as studio:
        id = studio.desk.submit("Binary search", approvals=["script", "storyboard"])["id"]
        job = studio.wait(id, "awaiting_approval")
        assert studio.store.open_question(id) == "script" and job["stages"][3]["activity"] == "waiting_for_approval" and not problems(job, "job")
        studio.desk.reject(id, "script", "Make the first line funnier.")
        studio.wait(id, "awaiting_approval")
        assert "Make the first line funnier." in studio.asked("scriptwriter")[-1]
        studio.desk.approve(id, "script")
        studio.wait(id, "awaiting_approval")
        assert studio.store.open_question(id) == "storyboard"
        studio.desk.approve(id, "storyboard")
        studio.wait(id)
        assert len(studio.attempts(id, "voice")) == 1


def test_kill_and_resume(animator, folder, until, moments):
    """The orchestrator is killed in the middle of stages. Each time it goes on, and finished stages are not repeated."""
    made = Studio(animator, folder, until=until)
    id = made.desk.submit("Binary search")["id"]
    for stage, frames in moments:
        child = subprocess.Popen([sys.executable, str(Path(__file__).resolve()), animator, "--work", str(folder), until, stage])
        end = time.monotonic() + 600
        while True:
            assert child.poll() is None and time.monotonic() < end, f"{stage} never began"
            now = next(s for s in made.desk.job(id)["stages"] if s["id"] == stage)
            if now["status"] == "running" and now.get("progress", {"done": 0})["done"] >= frames:
                break
            time.sleep(0.01)
        child.kill()
        child.wait()
        assert made.desk.job(id)["state"] == "running", "nobody could tidy up"
        time.sleep(0.5)  # The engine notices that nobody listens any more.
    done = {s["id"]: s.get("completed_at") for s in made.desk.job(id)["stages"] if s["status"] == "completed"}
    with made as studio:
        studio.wait(id)
        after = {s["id"]: s.get("completed_at") for s in studio.desk.job(id)["stages"]}
        assert all(after[stage] == at for stage, at in done.items()), (done, after)
        assert all(status == "completed" for status in (s["status"] for s in studio.desk.job(id)["stages"][:len(stages.STAGES)]))
        assert not list(studio.folder(id).glob("state/out/*")), "nothing half-made is left"
        for stage in stages.STAGES:
            assert len(studio.attempts(id, stage.id)) == 1 + [s for s, _ in moments].count(stage.id), stage.id
    return id


def test_video(animator, folder):
    """The exit check with stand-ins: one topic in, one finished video out, also after two crashes in the middle of drawing."""
    id = test_kill_and_resume(animator, folder, "packaging", [("preview_render", 200), ("final_render", 700)])
    job = folder / "jobs" / id
    report = read_json(job / "reports/production_report.json")
    assert not problems(report, "production_report") and all(check["passed"] for check in report["checks"]) and 40000 <= report["duration_ms"] <= 75000
    for output in report["outputs"]:
        assert file_digest(job / output["path"]) == output["sha256"], output["path"]
    final = read_json(job / "state/final_render.json")
    assert final["data"]["frames_reused"] > 0, "what was drawn before the crash is used"

    # Checks that must fail: a video with a black part, and one with a picture that is too small to be this one.
    settings = config.Config(read_json(ROOT / "config.example.json"))
    dark = job / "state/dark.mp4"
    subprocess.run([settings.tool("ffmpeg"), "-v", "error", "-y", "-t", "6", "-i", str(job / "previews/preview_001.mp4"), "-vf", "drawbox=c=black:t=fill:enable='between(t,3,3.5)'", str(dark)], check=True)
    files = {name: read_json(job / path) for name, path in (("project", "project.json"), ("timeline", "timeline/timeline.json"), ("resolved", "timeline/resolved.json"), ("script", "script/script.json"), ("review", "script/script_review.json"), ("storyboard", "storyboard/storyboard.json"))}
    files["timeline"]["audio"]["dialogue"].pop()
    still = {"code": "W_LONG_STILL", "severity": "warning", "message": "Nothing moves.", "time_ms": 21000}
    found = {check["id"]: check for check in qa.inspect(dark, {"audio": {"silent": False, "loudness_lufs": -20.0, "true_peak_db": -3.0}}, [still], ffmpeg=settings.tool("ffmpeg"), ffprobe=settings.tool("ffprobe"), **files)}
    failed = {id for id, check in found.items() if not check["passed"]}
    assert failed == {"picture_size", "duration", "no_black_picture", "loudness", "no_frozen_picture", "all_lines_once"}, failed
    assert found["no_black_picture"]["chunk_id"] == "chunk_01" and "chunk_id" in found["no_frozen_picture"]


class Painter(FakeLlm):
    """Chooses the picture of each part by a word in it. For the infographics it has no answer, so code makes them."""

    def __init__(self, sample):
        super().__init__({**sample["answers"], "infographic designer": [{}]})
        self.shows, self.look = sample["shows"], sample["look"]

    def generate_json(self, role, prompt, schema, *given, **more):
        if role == "art director":
            fields = schema["properties"]
            return {**self.look, "scheme": self.look["scheme"] if self.look["scheme"] in fields["scheme"]["enum"] else fields["scheme"]["enum"][0], "places": fields["places"]["items"]["enum"][:2],
                    "backgrounds": [fields["backgrounds"]["items"]["enum"][i % 3] for i in range(fields["backgrounds"]["minItems"])]}
        if role != "animation director":
            return super().generate_json(role, prompt, schema, *given, **more)
        self.asked.append((role, prompt))
        parts, before = [], None
        for part in re.split(r"\nPart \d+:\n", prompt.split("\n\nRules:")[0])[1:]:
            found = [each for each in self.shows if each[0] in part.lower()] or self.shows
            word, what, happens, label = next((each for each in found if each is not before), found[0])
            before = next(each for each in self.shows if each[0] == word)
            each = {"kind": "scene", "what": what, "how_many": 1, "beside": "", "label": label, "beside_label": "", "happens": happens, "moment": word.split()[0], "balthazar": False, "place": "stage"}
            parts.append({name: each[name] for name in schema["properties"]["parts"]["items"]["properties"]})
        return checked(role, {"parts": parts}, schema)


def mug():
    """A picture as a person would upload it: a product with clear surroundings."""
    picture = Image.new("RGBA", (900, 800), (0, 0, 0, 0))
    pen = ImageDraw.Draw(picture)
    pen.ellipse((560, 220, 860, 560), outline="#17131C", width=70)
    pen.ellipse((575, 235, 845, 545), outline="#2C3F7A", width=40)
    pen.rounded_rectangle((60, 90, 640, 740), 90, fill="#2C3F7A", outline="#17131C", width=16)
    pen.ellipse((60, 40, 640, 170), fill="#5F3B26", outline="#17131C", width=16)
    pen.ellipse((200, 280, 500, 580), fill="#F6CB45")
    pen.ellipse((290, 250, 560, 520), fill="#2C3F7A")
    out = io.BytesIO()
    picture.save(out, "PNG")
    return out.getvalue()


def ordered(animator, folder, name, until="scene_construction"):
    """One of the samples of kinds.json, made in a studio with a library of its own."""
    sample = KINDS[name]
    shutil.copytree(ROOT / "assets", folder / "assets")
    studio = Studio(animator, folder, until=until)
    studio.config["paths"]["assets"] = str(folder / "assets")
    studio.worker = control.Worker(studio.config, studio.store, llm=Painter(sample))
    studio.llm = studio.worker.runner.llm
    studio.worker.engine.command[1:1] = ["--assets", str(folder / "assets")]
    library = Library(studio.config, studio.store)
    library.approve(library.add("moon mug.png", mug())["id"], "prop.moon_mug", "sprite")
    with studio:
        id = studio.desk.submit(**{"duration_ms" if key == "target_duration_ms" else key: value for key, value in sample["brief"].items()})["id"]
        studio.wait(id)
        again = [row for row in studio.store.rows("SELECT stage, result FROM attempts WHERE job = ?", id) if row["result"] != "completed"]
        assert not again, (name, again)
    return studio, id


def test_kinds(animator, folder):
    """Other kinds of video: each with its own cast, length and pictures."""
    for name, seen in (("story", set()), ("howto", {"octopus"}), ("product", set()), ("own", {"balthazar"}), ("list", set())):
        studio, id = ordered(animator, folder / name, name)
        job = studio.folder(id)
        files = {each: read_json(job / path) for each, path in (("board", "storyboard/storyboard.json"), ("line", "timeline/timeline.json"), ("script", "script/script.json"), ("project", "project.json"))}
        assert not problems(files["board"], "storyboard") and not problems(files["script"], "script")
        clips, end = files["line"]["clips"], files["line"]["duration_ms"]
        allowed = pace.of(KINDS[name]["brief"])
        assert allowed.shortest <= end <= allowed.longest, (name, end)
        # Who is not in the video is never seen, and nobody is heard who is not there.
        shown = {who for who in ("balthazar", "octopus") if any(clip["type"] == "set" and clip["property"] == "visible" and clip["value"] and clip["target"] == who for clip in clips)}
        hidden = {who for who in ("balthazar", "octopus") if any(clip["type"] == "set" and clip["property"] == "visible" and not clip["value"] and clip["start_ms"] == 0 and clip["target"] == who for clip in clips)}
        assert shown <= seen and hidden >= {"balthazar", "octopus"} - seen, (name, shown, hidden)
        stages_shown = {shot["stage"] for chunk in files["board"]["chunks"] for shot in chunk["shots"]}
        assert ("studio" in stages_shown) == bool(seen), (name, stages_shown)
        shots = sorted(files["line"]["shots"], key=lambda shot: shot["start_ms"])
        assert max(b["start_ms"] - a["start_ms"] for a, b in zip(shots, [*shots[1:], {"start_ms": end}])) < 9000, (name, "a shot stands too long")
        own = [each for each in files["project"]["objects"] if each["type"] == "sprite" and each["asset"] == "prop.moon_mug"]
        assert bool(own) == (name == "product") == any(asset["id"] == "prop.moon_mug" for asset in files["project"]["assets"]), name
        assert ("music" in str(files["line"]["audio"].keys()) and bool(files["line"]["audio"].get("music"))) == (name != "own"), name
        if name == "product":
            assert "There are ready pictures of: moon mug." in studio.asked("animation director")[0] and files["board"]["look"]["scheme"] == "night city"
        if name == "own":
            assert "overexcited commentator" in studio.asked("screenwriter")[0]
        assert "Swearing is welcome" not in "".join(prompt for _, prompt in studio.llm.asked)


def main():
    animator = str(Path(sys.argv[1]).resolve())
    if "--work" in sys.argv:  # The process that gets killed. It lingers at the end of the stage, before the result is kept.
        stage = next(s for s in EVERY_STAGE if s.id == sys.argv[5])
        run = stage.run
        stage.run = lambda ctx: (run(ctx), time.sleep(5))
        with Studio(animator, Path(sys.argv[3]), until=sys.argv[4]):
            time.sleep(600)
    has_ffmpeg = bool(shutil.which("ffmpeg")) or any((ROOT / "tools/ffmpeg/bin").glob("ffmpeg*"))
    assert has_ffmpeg or not os.environ.get("AE_REQUIRE_FFMPEG"), "FFmpeg is missing"
    tests = {"corrections": test_corrections, "changed prompts": test_changed_prompts, "bad pictures": test_bad_pictures, "limits": test_limits, "approvals": test_approvals, "kinds": test_kinds,
             "kill and resume": lambda a, f: test_kill_and_resume(a, f, "scene_construction", [("voice", 0), ("visual_planning", 2), ("timeline", 0)]), **({"video": test_video} if has_ffmpeg else {})}
    only = sys.argv[2:]
    for name, test in tests.items():
        if only and name not in only:
            continue
        with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as temporary:
            begun = time.monotonic()
            test(animator, Path(temporary).resolve() / "new folder")
        print(f"ok    {name}, {time.monotonic() - begun:.0f} s", flush=True)


if __name__ == "__main__":
    main()

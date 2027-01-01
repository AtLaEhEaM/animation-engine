"""Takes a job through its stages (SPEC.md section 13.1), and goes on where it stopped after a pause or a crash.

What can go wrong on a computer that works alone is mended here: a stage that fails is tried again, a server that is
away is waited for, and files that a power cut damaged are made again.

A stage writes into a folder of its own. When it is done its files move into the job, and last of all a record is
written with the hashes of what went in and what came out. A stage with a record whose inputs are still the same is
skipped, so a job that is started again does only what is missing. Changing a file by hand, for example the
storyboard, makes the stages after it run again.
"""
import json, shutil, sys, threading, time, traceback
from pathlib import Path

from .. import prompts
from ..agents import PROMPT_VERSION
from ..documents import digest, file_digest, intact, read_json, read_or_none, replace, settle, utc_now, write_json
from ..engine import EngineError
from ..feedback import block
from ..providers import ProviderError, Unavailable, WrongAnswer
from . import stages as all_stages
from .stages import CHECKPOINTS, GoBack, StageError

RECORDS, OUT = "state/stages", "state/out"
PAUSES = (2, 10)  # Seconds before the second and the third attempt, if the computer and not the model was the reason.
ROOM = 1 << 30  # Bytes that have to be free before a stage begins.


class Stopped(BaseException):
    """The job has to stop now. Not an Exception, so that no stage mistakes it for a failure."""

    def __init__(self, state):
        super().__init__(state)
        self.state = state


class Record:
    """What a job's folder says about its stages. Used by the runner and by commands that change a job."""

    def __init__(self, folder):
        self.folder = Path(folder)

    def stage(self, id):
        """The record of a finished stage, or None. Without its record, a stage is simply done again."""
        found = read_or_none(self.folder / RECORDS / f"{id}.json")
        return found if isinstance(found, dict) and {"input_hash", "outputs"} <= found.keys() else None

    def forget(self, id):
        (self.folder / RECORDS / f"{id}.json").unlink(missing_ok=True)

    def notes(self, stage=None):
        all = read_or_none(self.folder / "state/notes.json") or {}
        return all if stage is None else all.get(stage, {})

    def note(self, stage, notes):
        """What a stage has to do better. What was drawn wrong in an old script says nothing about a new one."""
        all = self.notes()
        all[stage] = notes
        for later in {"research": ("script", "visual_planning"), "script": ("visual_planning",)}.get(stage, ()):
            all.pop(later, None)
        write_json(self.folder / "state/notes.json", all)

    def again(self, stage, comment=None, chunk=None):
        """A person wants this stage done again, differently: all of it, or the picture of one chunk."""
        old = self.notes(stage)
        if stage == "visual_planning":
            story = self.folder / "script/story_chunks.json"
            chunks = [c["id"] for c in read_json(story)["chunks"]] if story.exists() else []
            if chunk and chunk not in chunks:
                raise ValueError(f"There is no chunk called {chunk}. The chunks are: {', '.join(chunks) or 'not planned yet'}.")
            notes = dict(old)
            for each in [chunk] if chunk else chunks:
                notes[each] = {"times": 0, "again": old.get(each, {}).get("again", 0) + 1, "mistakes": [comment or "A person did not like the picture. Make a different one."]}
        else:
            notes = {"again": old.get("again", 0) + 1, **({"changes": [comment]} if comment else {})}
        self.note(stage, notes)
        self.forget(stage)


class Context:
    """What a stage can use."""

    def __init__(self, runner, job):
        self.runner, self.store, self.config = runner, runner.store, runner.config
        self.engine, self.llm, self.tts, self.research = runner.engine, runner.llm, runner.tts, runner.research
        self.id, self.brief = job["id"], job["brief"]
        self.job = runner.config.jobs / job["id"]
        self.record = Record(self.job)
        self.attempts = self.config["llm"].get("max_attempts", 3)
        self.ffmpeg, self.ffprobe = self.config.tool("ffmpeg"), self.config.tool("ffprobe")
        self.out = self.job / OUT
        self.stage, self.asked, self.looked, self.told = None, 0, 0.0, 0.0
        self.written, self.warned = [], []
        self.failed = None  # Why the attempt before this one failed: faults and the answer. The next question tells the model.
        self.last_answer = None

    def begin(self, stage):
        shutil.rmtree(self.out, ignore_errors=True)
        self.out.mkdir(parents=True)
        self.stage, self.written, self.warned = stage, [], []

    # ---- Stopping ----

    def check(self, pause=False):
        """Raises if the job has to stop. Called often, so it looks into the database a few times a second at most."""
        if time.monotonic() - self.looked < 0.3:
            return
        self.looked = time.monotonic()
        if self.runner.stopping.is_set():
            raise Stopped("queued")
        wish = self.store.wish(self.id)
        if wish == "cancel":
            raise Stopped("cancelled")
        if wish == "pause" and pause:
            raise Stopped("paused")

    def rest(self, seconds):
        """Waits, but not longer than the job may go on."""
        end = time.monotonic() + seconds
        while (left := end - time.monotonic()) > 0:
            self.check(pause=True)
            self.runner.stopping.wait(min(left, 0.3))

    def patiently(self, action):
        """Does something that needs a server or free disk space. While that is missing it waits, so that a restart of
        the model's server in the night costs minutes and not the job."""
        end, wait = time.monotonic() + self.config["limits"].get("wait_for_services_s", 1800), 2
        told = False
        while True:
            try:
                result = action()
                if told:
                    self.log("It goes on.")
                return result
            except Unavailable as error:
                left = end - time.monotonic()
                if left <= 0:
                    raise ProviderError(f"{error} The job waited long enough.", permanent=True) from None
                if not told:
                    self.log(f"{error} The job waits for up to {max(1, round(left / 60))} minutes and tries again.", severity="warning")
                    told = True
                self.rest(min(wait, left))
                wait = min(60, wait * 2)

    def room(self):
        free = shutil.disk_usage(self.job).free
        if free < ROOM:
            raise Unavailable(f"The disk is almost full: {free / 1e9:.1f} GB are free, {ROOM / 1e9:.1f} GB are needed.")

    # ---- What a stage tells ----

    def activity(self, what):
        self.store.set_stage(self.id, self.stage, activity=what)

    def progress(self, done, total, unit):
        if done in (0, total) or time.monotonic() - self.told > 0.5:
            self.told = time.monotonic()
            self.store.set_stage(self.id, self.stage, done=done, total=total, unit=unit)

    def log(self, message, data=None, severity="info", component="orchestrator"):
        self.store.event(message, self.id, self.stage, severity, component, data)

    def warn(self, message):
        """A warning that also goes into the production report."""
        self.warned.append(message)
        self.log(message, severity="warning")

    def warnings(self):
        return [text for stage in all_stages.STAGES for text in (self.record.stage(stage.id) or {}).get("warnings", [])] + self.warned

    def notes(self, stage):
        return self.record.notes(stage)

    def made(self, path):
        """The engine wrote this file into the job itself."""
        self.written.append(path)

    # ---- What a stage uses ----

    def ask(self, role, prompt, schema, system="", think=False):
        """The checked answer of the model. `think` is for questions that are worth the time."""
        system, prompt, problem = prompts.told(self.config, role, system, prompt, sys._getframe(1))  # As a person changed it.
        if problem:
            self.warn(f"The changed prompt of the {role} cannot be used, so the built-in one is: {problem}")
        self.asked += 1
        self.activity("waiting_for_model")
        begun, speaking = time.monotonic(), False

        def check():
            nonlocal speaking
            if not speaking:
                speaking = True
                self.activity("model_generating")
            self.check()

        def answered(prompt, attempt, think):
            since, self.llm.spent = time.monotonic(), None
            try:
                return self.patiently(lambda: self.llm.generate_json(role, prompt, schema, system, check, attempt, think, self.check))
            finally:
                if self.llm.spent:  # Also for answers that could not be used, because they cost as much.
                    with open(self.job / "state/tokens.jsonl", "a", encoding="utf-8") as file:
                        file.write(json.dumps({"stage": self.stage, "role": role, "model": self.llm.name, **self.llm.spent, "seconds": round(time.monotonic() - since, 1)}) + "\n")

        attempt = self.asked + 100 * self.notes(self.stage).get("again", 0)
        told, self.failed = prompt + block(*self.failed) if self.failed else prompt, None
        try:
            try:
                answer = answered(told, attempt, think)
            except WrongAnswer as error:  # Once more at once, with the exact places. What fails again is for the stage.
                self.log(f"The answer of the {role} has mistakes. It is told which and asked again. " + " ".join(error.faults), {"model": self.llm.name, "prompt": told, "answer": error.answer}, "warning", "model")
                told, speaking = prompt + block(error.faults, error.answer), False
                answer = answered(told, attempt + 50, think and not error.cut)  # Whoever thought until the room was used up answers directly now.
        finally:
            self.activity("engine_executing")
        prompt, self.last_answer = told, answer
        seconds, spent = time.monotonic() - begun, self.llm.spent
        self.log(f"The {role} answered in {seconds:.0f} seconds.", {"model": self.llm.name, "prompt": prompt, "answer": answer, **({"tokens": spent} if spent else {})}, component="model")
        return answer

    def tokens(self):
        """What the model read and wrote for this video so far, in all tries."""
        file = self.job / "state/tokens.jsonl"
        rows = []
        for line in file.read_text("utf-8", errors="replace").splitlines() if file.exists() else []:
            try:
                rows.append(json.loads(line))
            except ValueError:  # Cut off by a crash.
                pass
        add = lambda rows: {"answers": len(rows), **{kind: sum(row.get(kind, 0) for row in rows) for kind in ("prompt", "answer", "thinking")}}
        return {**add(rows), "stages": {stage: add([row for row in rows if row["stage"] == stage]) for stage in dict.fromkeys(row["stage"] for row in rows)}}

    def cast(self, who):
        """What a person chose for a character in settings/cast.json."""
        path = self.config.home / "settings/cast.json"
        return read_json(path).get("characters", {}).get(who, {}) if path.exists() else {}

    def pictures(self):
        """The asset library's list, for a person's own pictures (pictures/own.py)."""
        return read_or_none(self.config.path(self.config["paths"]["assets"]) / "manifest.json") or {"assets": []}

    def voice_of(self, who):
        voice = self.cast(who).get("voice", {})
        return voice.get("id") or self.config["tts"]["voices"][who], voice.get("speed") or self.config["tts"].get("speeds", {}).get(who, 1.0)

    def render(self, method, **params):
        self.activity("rendering_frames")
        return self.engine.render(method, lambda done, total: self.progress(done, total, "frames"), lambda: self.check(pause=True), project=str(self.job), **params)


class Runner:
    def __init__(self, store, config, engine, llm, tts, research):
        self.store, self.config, self.engine, self.llm, self.tts, self.research = store, config, engine, llm, tts, research
        self.stopping = threading.Event()
        self.program = self.library = None

    # ---- One job ----

    def run(self, id):
        """Works on a job until it is finished, fails, or has to stop. Raises only if the database cannot be used."""
        job = self.store.job(id)
        self.program = self.library = None  # Either may have been updated since the last job.
        ctx = Context(self, job)
        ctx.job.mkdir(parents=True, exist_ok=True)
        try:
            self.stages(ctx, job)
            state = "completed"
            self.store.event("The video is finished: final/video.mp4", id)
            if (used := ctx.tokens())["answers"]:
                self.store.event(f"The model read {used['prompt']:,} and wrote {used['answer']:,} tokens, {used['thinking']:,} of them while thinking, in {used['answers']} answers.", id, data=used)
        except Stopped as stop:
            state = stop.state
            self.store.event({"paused": "Paused. What is finished is kept.", "cancelled": "Cancelled.", "queued": "Stopped with the orchestrator. The job goes on when it starts again.", "awaiting_approval": "Waiting for a person to look."}[state], id)
        except Exception as error:
            state = "failed"
            self.store.event(f"The job failed: {error}", id, ctx.stage, "error", data=None if isinstance(error, StageError) else {"trace": traceback.format_exc()})
        if ctx.stage and state != "completed":
            self.store.run("UPDATE stages SET status = ?, activity = ? WHERE job = ? AND status = 'running'", {"failed": "failed", "cancelled": "cancelled"}.get(state, "pending"), "none", id)
        shutil.rmtree(ctx.out, ignore_errors=True)  # Before anybody hears that the job has ended.
        self.store.set_job(id, state=state, wish=None)
        return state

    def stages(self, ctx, job):
        number = 0
        while number < len(all_stages.STAGES):
            stage = all_stages.STAGES[number]
            ctx.stage, ctx.looked, ctx.failed = stage.id, 0, None
            ctx.check(pause=True)
            hash = self.input_hash(ctx, stage)
            record = ctx.record.stage(stage.id)
            if not (record and record["input_hash"] == hash and all(intact(ctx.job / path) for path in record["outputs"])):
                try:
                    record = self.work(ctx, stage, hash)
                except GoBack as back:
                    to = [s.id for s in all_stages.STAGES].index(back.stage)
                    ctx.log(f"Back to {back.stage}: {back}", severity="warning")
                    ctx.record.note(back.stage, {**ctx.record.notes(back.stage), **back.notes})
                    for later in all_stages.STAGES[to:number + 1]:
                        self.store.set_stage(ctx.id, later.id, status="pending", activity="none", done=None, total=None)
                    number = to
                    continue
            elif next(s for s in job["stages"] if s["id"] == stage.id)["status"] != "completed":
                self.store.set_stage(ctx.id, stage.id, status="completed", activity="none", input_hash=hash, outputs=list(record["outputs"]))
            self.checkpoint(ctx, stage, record, job)
            number += 1

    def checkpoint(self, ctx, stage, record, job):
        point = CHECKPOINTS.get(stage.id)
        if point not in job["approvals_required"]:
            return
        if self.store.ask(ctx.id, point, digest(record["input_hash"], record["outputs"])) != "approved":
            self.store.set_stage(ctx.id, stage.id, activity="waiting_for_approval")
            raise Stopped("awaiting_approval")
        self.store.set_stage(ctx.id, stage.id, activity="none")

    def input_hash(self, ctx, stage):
        """Everything that decides what the stage makes."""
        parts = [stage.id, ctx.notes(stage.id)]
        if stage.model:
            parts += [PROMPT_VERSION, ctx.llm.name]
        if stage.engine:
            self.program = self.program or file_digest(self.config.engine)
            self.library = self.library or self.library_digest()
            parts += [self.program, self.library]
        if stage.settings:
            parts.append(stage.settings(ctx))
        for path in stage.inputs:
            files = sorted((ctx.record.stage("voice") or {"outputs": {}})["outputs"]) if path == "audio/" else [path]
            parts += [part for file in files for part in (file, ctx.job / file)]
        return digest(*parts)

    def library_digest(self):
        """The versions of all pictures, sounds, fonts and templates. The manifest has the hash of every asset."""
        templates = self.config.home / "templates"
        files = [self.config.path(self.config["paths"]["assets"]) / "manifest.json", *sorted(templates.rglob("*.json"))]
        return digest(*files)

    def work(self, ctx, stage, hash):
        """Tries a stage until it works or its attempts are used up. Returns its record."""
        store, last = self.store, None
        for attempt in range(1, ctx.attempts + 1):
            store.set_job(ctx.id, current_stage=stage.id)
            # Before the stage shows as running, so that a crash right here cannot lose the attempt.
            store.run("INSERT INTO attempts (job, stage, attempt, started_at) VALUES (?,?,?,?)", ctx.id, stage.id, attempt, utc_now())
            store.set_stage(ctx.id, stage.id, status="running", activity="engine_executing", attempt=attempt, started_at=utc_now(), completed_at=None, done=None, total=None, input_hash=hash, errors=[])
            ctx.log(f"{stage.id} starts." if attempt == 1 else f"{stage.id} starts again, attempt {attempt} of {ctx.attempts}.")
            ctx.begin(stage.id)
            begun, result, message = time.monotonic(), "failed", None
            pause = 0
            try:
                ctx.patiently(ctx.room)
                stage.run(ctx)
                ctx.activity("validating")
                record = self.finish(ctx, stage, hash)
                result = "completed"
                store.set_stage(ctx.id, stage.id, status="completed", activity="none", completed_at=utc_now(), outputs=list(record["outputs"]))
                ctx.log(f"{stage.id} is done after {time.monotonic() - begun:.1f} seconds.", {"outputs": list(record["outputs"])})
                return record
            except GoBack as back:
                self.finish(ctx, stage, None)  # What it found out can be read, but the stage does not count as done.
                result, message = "sent_back", str(back)
                raise
            except Stopped as stop:
                result = stop.state
                raise
            except Exception as error:
                last, message = error, str(error) or type(error).__name__
                final = getattr(error, "permanent", False) or attempt == ctx.attempts
                store.set_stage(ctx.id, stage.id, errors=(getattr(error, "errors", None) or [{"code": "E_STAGE", "severity": "error", "message": message}])[:20])
                ctx.log(message, None if isinstance(error, (StageError, ProviderError)) else {"trace": traceback.format_exc()}, "error" if final else "warning")
                if final:
                    raise
                if stage.model and isinstance(error, (StageError, WrongAnswer)):
                    ctx.failed = (error.faults, error.answer) if isinstance(error, WrongAnswer) else ([message], None)
                if not isinstance(error, (StageError, ProviderError, EngineError)):
                    pause = PAUSES[min(attempt, len(PAUSES)) - 1]
            finally:
                store.run("UPDATE attempts SET ended_at = ?, result = ?, message = ? WHERE number = (SELECT MAX(number) FROM attempts WHERE job = ? AND stage = ?)", utc_now(), result, message, ctx.id, stage.id)
            ctx.rest(pause)
        raise last

    def finish(self, ctx, stage, hash):
        """Moves what the stage made into the job and writes its record last, so that a crash in between only repeats the stage."""
        ctx.record.forget(stage.id)
        made = [path.relative_to(ctx.out).as_posix() for path in sorted(ctx.out.rglob("*")) if path.is_file()]
        for path in made:
            (ctx.job / path).parent.mkdir(parents=True, exist_ok=True)
            settle(ctx.out / path)
            replace(ctx.out / path, ctx.job / path)
        for path in ctx.written:
            settle(ctx.job / path)
        record = {"stage": stage.id, "input_hash": hash, "completed_at": utc_now(), "outputs": {path: file_digest(ctx.job / path) for path in made + ctx.written}, "warnings": ctx.warned}
        if hash:
            write_json(ctx.job / RECORDS / f"{stage.id}.json", record)
        return record

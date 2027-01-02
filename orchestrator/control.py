"""What people and agents can do with jobs, and the worker that does the jobs. The web interface, the command line and
the MCP tools all use this, so an action means the same everywhere."""
import os, re, secrets, shutil, subprocess, threading, time, traceback

from . import kinds, providers
from .agents.stylist import SCHEMES
from .documents import problems, replace, schema
from .drawings import Homework
from .engine import Engine, EngineError
from .errors import Missing, Refused
from .providers.local_model import SERVER
from .pipeline.runner import Record, Runner, Stopped
from .pipeline.stages import REJECTED, REPAIRS, REVIEWS, STAGES
from .store import Store

ORDER = [stage.id for stage in STAGES]


class Desk:
    def __init__(self, config, store=None):
        self.config, self.store = config, store or Store(config.database)
        self.mixing = threading.Lock()

    def job(self, id):
        found = self.store.job(id)
        if not found:
            raise Missing(f"There is no job {id}.")
        return found

    def record(self, id):
        return Record(self.config.jobs / id)

    def submit(self, topic, details=(), audience=None, format="wide", duration_ms=50000, approvals=None, priority=0, notes=None, kind=None, form=None, true=None, cast=None, swearing=None, scheme=None, music=None):
        """Puts a new video in the queue and returns its job. kinds.py has what can be chosen."""
        brief = {"topic": " ".join(str(topic).split()), "details": list(details), "target_duration_ms": duration_ms, "format": format, **({"audience": audience} if audience else {}), **({"notes": notes.strip()} if notes and notes.strip() else {}),
                 **({"form": form.strip()} if form and form.strip() else {}), **{key: value for key, value in (("kind", kind), ("true", true), ("cast", cast), ("swearing", swearing), ("scheme", scheme), ("music", music)) if value is not None}}
        approvals = self.config["approvals"] or [] if approvals is None else list(approvals)
        shape = schema("job")["properties"]
        wrong = problems(brief, {**shape["brief"]}) + problems(approvals, shape["approvals_required"]) + ([] if len(brief["topic"]) <= 300 else ["topic: at most 300 letters. Put the rest into details."])
        wrong = wrong or kinds.wrong(brief) + ([] if scheme in (None, *SCHEMES) else [f"There are no colours called {scheme}. There are: {', '.join(SCHEMES)}."])
        if wrong:
            raise Refused("; ".join(wrong))
        letters = "0123456789abcdefghijklmnopqrstuvwxyz"
        id = f"job_{time.strftime('%Y%m%d')}_{''.join(secrets.choice(letters) for _ in range(6))}"
        try:
            directory = (self.config.jobs / id).relative_to(self.config.home).as_posix()
        except ValueError:  # The jobs are kept elsewhere.
            directory = f"jobs/{id}"
        self.store.add_job(id, brief["topic"], brief, approvals, int(priority), directory, [(s.id, [i for i in s.inputs if not i.endswith("/")]) for s in STAGES], self.config["llm"].get("max_attempts", 3))
        self.store.event("Waiting in the queue.", id)
        return self.job(id)

    def pause(self, id):
        state = self.job(id)["state"]
        if state == "queued":
            self.store.set_job(id, state="paused")
        elif state == "running":
            self.store.set_job(id, wish="pause")
            self.store.event("Asked to pause. It stops after this stage, or after the frames it is drawing.", id)
        else:
            raise Refused(f"The job is {state}, so it cannot be paused.")
        return self.job(id)

    def resume(self, id):
        state = self.job(id)["state"]
        if state == "running" and self.store.wish(id) == "pause":
            self.store.set_job(id, wish=None)
        elif state in ("paused", "failed", "cancelled"):
            self._queue(id, "Goes on from the last finished stage.")
        else:
            raise Refused(f"The job is {state}, so there is nothing to resume." + (" It waits for an approval." if state == "awaiting_approval" else ""))
        return self.job(id)

    def cancel(self, id):
        state = self.job(id)["state"]
        if state == "running":
            self.store.set_job(id, wish="cancel")
        elif state in ("completed", "cancelled"):
            raise Refused(f"The job is {state} already.")
        else:
            self.store.set_job(id, state="cancelled", wish=None)
            self.store.event("Cancelled.", id)
        return self.job(id)

    def delete(self, id):
        """Removes a job with all its files, for good. Refuses while it is being made or a file of it is open."""
        job, home = self.job(id), self.config.jobs
        if not self.store.run("UPDATE jobs SET state = 'cancelled', wish = NULL WHERE id = ? AND state != 'running'", id):
            raise Refused("This video is being made. Cancel it first.")
        # Renamed first: Windows does that only if no file in it is open, so a job is never half deleted.
        folder, away = home / id, home / f".deleted_{id}"
        if folder.exists():
            try:
                replace(folder, away)
            except OSError:
                self.store.set_job(id, state=job["state"])
                raise Refused("A file of this video is open in another program or a player. Close it and try again. Nothing was deleted.") from None
        self.store.remove_job(id)
        for left in home.glob(".deleted_job_*"):
            shutil.rmtree(left, ignore_errors=True)
        self.store.event(f"The video \"{job['title']}\" was deleted.")

    def retry(self, id, stage=None):
        """Does a stage again, and then those after it that depend on it. Without a stage, the one that failed."""
        job = self._idle(id)
        record = self.record(id)
        if stage is None:
            stage = next((s["id"] for s in job["stages"] if s["status"] == "failed"), None)
            if not stage:
                raise Refused("No stage of this job failed. Name the stage to do again.")
            # If the rounds between stages are used up, the retry has to begin where the mistake was made.
            script, pictures = record.notes("script"), record.notes("visual_planning")
            if stage == "script_review" and script.get("round", 1) >= REVIEWS or stage == "voice" and script.get("lengths", 0) >= 3:
                stage = "script"
            elif stage in ("timeline", "preview_qa"):
                for chunk in [chunk for chunk, note in pictures.items() if note.get("times", 0) >= REPAIRS]:
                    record.again("visual_planning", "; ".join(pictures[chunk]["mistakes"]), chunk)
        elif stage not in ORDER:
            raise Refused(f"There is no stage called {stage}. The stages are: {', '.join(ORDER)}.")
        # Finished recordings that are wanted again have to sound different. After a failure, the lines that worked are kept.
        done = any(s["id"] == stage and s["status"] == "completed" for s in job["stages"])
        if next(s for s in STAGES if s.id == stage).model or stage == "voice" and done:
            record.again(stage)
        else:
            record.forget(stage)
        self._reset(id, stage)
        self._queue(id, f"Does {stage} again.")
        return self.job(id)

    def regenerate(self, id, chunk, comment=None):
        """Draws the picture of one chunk anew and makes the video again. The other chunks are kept."""
        self._idle(id)
        try:
            self.record(id).again("visual_planning", comment, chunk)
        except ValueError as error:
            raise Missing(str(error)) from None
        self._reset(id, "visual_planning")
        self._queue(id, f"Makes a new picture for {chunk}.")
        return self.job(id)

    def rerender(self, id):
        """Renders the project as it is now, for example after a change by hand."""
        self._idle(id)
        if not (self.config.jobs / id / "project.json").exists():
            raise Refused("The job has no project yet.")
        self.record(id).forget("final_render")
        self._reset(id, "final_render")
        self._queue(id, "Renders the video again.")
        return self.job(id)

    def download(self, id, sounds=True, music=True):
        """The finished video, without its sound effects or its music if they are not wanted. Returns the path of the file."""
        job = self._idle(id)
        folder, video = self.config.jobs / id, "final/video.mp4"
        if next(s for s in job["stages"] if s["id"] == "final_render")["status"] != "completed" or not (folder / video).is_file():
            raise Refused("The final video is not finished yet.")
        if sounds and music:
            return video
        without = "sounds_and_music" if not sounds and not music else "music" if sounds else "sounds"
        name = f"final/video_without_{without}.mp4"
        with self.mixing:
            if (folder / name).is_file() and (folder / name).stat().st_mtime >= (folder / video).stat().st_mtime:
                return name
            engine = Engine(self.config.engine, self.config.jobs, "cpu", home=self.config.home)  # Its own, so that it does not wait for a video that is being made.
            sound, unfinished = folder / f"audio/mix_without_{without}.wav", folder / f"state/{without}.mp4"
            try:
                engine.do("audio.mix", project=str(folder), without=without)
                # Only the sound is made anew. The pictures are copied as they are.
                done = subprocess.run([self.config.tool("ffmpeg"), "-v", "error", "-nostdin", "-y", "-i", str(folder / video), "-i", str(sound), "-map", "0:v:0", "-map", "1:a:0", "-c:v", "copy", "-c:a", "aac", "-b:a", "192k", "-movflags", "+faststart", str(unfinished)],
                                      capture_output=True, timeout=300)
                if done.returncode:
                    raise Refused("FFmpeg could not make this version: " + done.stderr.decode(errors="replace")[:300])
                replace(unfinished, folder / name)
            except (EngineError, OSError, subprocess.TimeoutExpired) as error:
                raise Refused(f"This version could not be made: {error}") from None
            finally:
                engine.close()
                sound.unlink(missing_ok=True)
                unfinished.unlink(missing_ok=True)
        return name

    def approve(self, id, checkpoint, comment=None):
        self._waiting(id, checkpoint)
        self.store.decide(id, checkpoint, "approved", comment)
        self._queue(id, f"{checkpoint} was approved.")
        return self.job(id)

    def reject(self, id, checkpoint, comment=None, chunk=None):
        """Sends the work back with a comment for the model."""
        self._waiting(id, checkpoint)
        try:
            self.record(id).again(REJECTED[checkpoint], comment, chunk)
        except ValueError as error:
            raise Missing(str(error)) from None
        self.store.decide(id, checkpoint, "rejected", comment)
        self._reset(id, REJECTED[checkpoint])
        self._queue(id, f"{checkpoint} was sent back" + (f": {comment}" if comment else "."))
        return self.job(id)

    def files(self, id):
        self.job(id)
        root = self.config.jobs / id
        return [{"path": path.relative_to(root).as_posix(), "bytes": path.stat().st_size} for path in sorted(root.rglob("*")) if path.is_file() and not path.is_symlink() and path.relative_to(root).parts[0] not in ("state", "renders") and not path.name.startswith(".")]

    def file(self, id, path):
        """A file of a job. Nothing outside its folder can be reached."""
        self.job(id)
        root = (self.config.jobs / id).resolve()
        found = (root / path).resolve()
        if not re.fullmatch(r"[A-Za-z0-9_\-./]+", path) or not found.is_relative_to(root) or not found.is_file():
            raise Missing(f"The job has no file {path}.")
        return found

    # ---- Shared ----

    def _idle(self, id):
        job = self.job(id)
        if job["state"] in ("running", "queued"):
            raise Refused(f"The job is {job['state']}. Pause or cancel it first.")
        return job

    def _waiting(self, id, checkpoint):
        open = self.store.open_question(id) if self.job(id)["state"] == "awaiting_approval" else None
        if open != checkpoint:
            raise Refused(f"The job does not wait for an approval of {checkpoint}." + (f" It waits for {open}." if open else ""))

    def _reset(self, id, stage):
        for each in ORDER[ORDER.index(stage):]:
            self.store.set_stage(id, each, status="pending", activity="none", attempt=0, done=None, total=None, errors=[])

    def _queue(self, id, message):
        self.store.set_job(id, state="queued", wish=None)
        self.store.event(message, id)


class Lock:
    """Held by the one process that works on the jobs. The operating system lets go of it when that process ends."""

    def __init__(self, path):
        self.path, self.file = path, None

    def take(self):
        self.path.parent.mkdir(parents=True, exist_ok=True)
        file = open(self.path, "a+b")
        try:
            if os.name == "nt":
                import msvcrt
                file.seek(0)
                msvcrt.locking(file.fileno(), msvcrt.LK_NBLCK, 1)
            else:
                import fcntl
                fcntl.flock(file, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError:
            file.close()
            return False
        self.file = file
        return True

    def free(self):
        if self.file:
            self.file.close()
            self.file = None

    def held(self):
        """Whether some process works on the jobs now."""
        if self.file:
            return True
        if self.take():
            self.free()
            return False
        return True


def lock_of(config):
    return Lock(config.database.with_name("worker.lock"))


class Worker:
    """Does one job after the other, in a thread of its own."""

    def __init__(self, config, store, engine=None, llm=None, tts=None, research=None):
        self.config, self.store, self.lock = config, store, lock_of(config)
        self.engine = engine or Engine(config.engine, config.jobs, config["render"].get("renderer", "auto"), config.tool("ffmpeg"), config.home)
        made = providers.make(config)
        self.runner = Runner(store, config, self.engine, llm or made["llm"], tts or made["tts"], research or made["research"])
        self.thread, self.now, self.settings, self.lost = None, None, None, False
        self.homework, self.looked = Homework(store), 0.0

    def start(self):
        """False if another process works on the jobs already."""
        if not self.lock.take():
            return False
        self.config.jobs.mkdir(parents=True, exist_ok=True)
        self.store.recover()
        self.thread = threading.Thread(target=self._loop, name="worker")
        self.thread.start()
        return True

    def use(self, config):
        """New settings. The job that is being done now still ends with the old ones."""
        self.settings = config

    def _loop(self):
        trouble = 0
        while not self.runner.stopping.is_set():
            try:
                self._turn()
                trouble = 0
            except Exception as error:  # For example a full disk or a locked database. The worker must outlive it.
                trouble += 1
                try:
                    self.store.event(f"The orchestrator could not go on: {error}. It tries again.", self.now, severity="error", data={"trace": traceback.format_exc()})
                except Exception:
                    pass
                self.runner.stopping.wait(min(60, 2 ** trouble))
                self.lost = True

    def _turn(self):
        if self.lost:
            self.store.recover()
            self.lost = False
        if self.settings:
            self.config, self.settings = self.settings, None
            self.runner.config = self.config
            self.runner.llm, self.runner.tts, self.runner.research = providers.make(self.config).values()
        self.now = self.store.next_job()
        if self.now:
            self.runner.run(self.now)
            self.now = None
        elif not self._homework():
            self.runner.stopping.wait(0.5)

    def _homework(self):
        """While no video waits, the model works on the library. It stops at once for a video or for new settings."""
        try:
            return self.homework.step(self.runner.llm, self.config["asset_library"], self._disturb)
        except Stopped:
            return True

    def _disturb(self):
        if self.runner.stopping.is_set() or self.settings:
            raise Stopped("queued")
        if time.monotonic() - self.looked >= 0.3:
            self.looked = time.monotonic()
            if self.store.rows("SELECT id FROM jobs WHERE state = 'queued' LIMIT 1"):
                raise Stopped("queued")

    def stop(self):
        self.runner.stopping.set()
        if self.thread:
            self.thread.join()
        SERVER.stop()
        self.engine.close()
        self.lock.free()


def doctor(config, engine=None):
    """What is ready and what is missing, as (name, whether it is fine, text)."""
    out = []
    if not config.engine.is_file():
        return [("engine", False, f"{config.engine} is missing. Build it, or download it as docs/getting_started.md says.")]
    own = engine or Engine(config.engine, config.jobs, config["render"].get("renderer", "auto"), config.tool("ffmpeg"), config.home)
    try:
        config.jobs.mkdir(parents=True, exist_ok=True)
        info = own.do("engine.info")["data"]
        out.append(("engine", True, f"version {info['engine']['version']}"))
    except Exception as error:
        out.append(("engine", False, str(error)))
    finally:
        if not engine:
            own.close()
    for name in ("ffmpeg", "ffprobe"):
        found = config.tool(name)
        out.append((name, bool(found), found or f"{config.path(config['paths'][name])} is missing. Get it with: python tools/get_ffmpeg.py"))
    made = providers.make(config)
    for name, label in (("llm", "language model"), ("tts", "voices")):
        missing = made[name].ready()
        out.append((label, not missing, missing or made[name].name))
    notes = config.home / config["research"].get("notes", "notes")
    count = sum(1 for p in notes.rglob("*") if p.suffix in (".md", ".txt")) if notes.is_dir() else 0
    out.append(("research", True, f"{count} notes, " + ("then Wikipedia" if config["research"].get("provider") == "wikipedia" else "no web")))
    free = shutil.disk_usage(config.jobs if config.jobs.exists() else config.home).free
    out.append(("disk", free > 2e9, f"{free / 1e9:.0f} GB free"))
    return out

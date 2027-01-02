"""Many jobs in a row, with crashes in every stage, and nobody there to help. The exit check of Phase 9.

Usage: python soak_test.py <animator> [--jobs 10] [--seed 1] [--folder <keep everything here>]

The language model is canned and the voice hums, everything else is real. The first job of each format is left alone.
All others are interrupted, and their videos have to be the same as that one, picture by picture. The only thing that
the test does after a crash is what anybody would do: it starts the orchestrator again.
"""
import argparse, json, os, random, signal, subprocess, sys, tempfile, threading, time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
sys.path[0] = str(ROOT)
try:
    import fastapi, httpx, jsonschema, keyring, numpy, psutil
except ImportError as error:
    assert not os.environ.get("AE_REQUIRE_MCP"), error
    print(f"skipped: {error}")
    sys.exit(0)

from orchestrator import config, control
from orchestrator.documents import file_digest, problems, read_json, write_json
from orchestrator.pipeline import runner, stages
from orchestrator.providers import Unavailable
from orchestrator.providers.llm import FakeLlm

TOPICS = ["Binary search", "How binary search halves a list", "Why sorted lists are fast", "Finding a word in a dictionary", "Searching without looking at everything",
          "Guess the number", "Halving", "Logarithms for programmers", "Sorted arrays", "How a computer finds a name"]
# When the orchestrator dies: before a stage, in the middle, when everything is made but not yet kept, and while it is moved into the job.
MOMENTS = ("before", "during", "after", "while_keeping")
ASKING = [s.id for s in stages.STAGES if s.model]
LONG = ["animation", "preview_render", "final_render"]


def settings(animator, folder):
    made = read_json(ROOT / "config.example.json")
    made["paths"].update(engine=animator, jobs=str(folder / "jobs"), database=str(folder / "jobs.db"))
    made["research"], made["tts"]["provider"], made["render"]["renderer"], made["render"]["video_encoder"], made["approvals"] = {"provider": "none"}, "fake", "cpu", "libx264", []
    return config.Config(made)


def plan(ids, calm, dice):
    """Which faults each job gets. Every stage is hit by a crash, and every kind of fault happens."""
    order, faults = [s.id for s in stages.STAGES], []
    hurt = [id for id in ids if id not in calm]
    crashes = [(stage, MOMENTS[(i + dice.randrange(4)) % 4]) for i, stage in enumerate(order)] + [("preview_render", "during"), ("final_render", "during"), ("final_render", "while_keeping")]
    dice.shuffle(crashes)
    for number, (stage, moment) in enumerate(crashes):
        faults.append({"job": hurt[number % len(hurt)], "stage": stage, "kind": "crash", "moment": moment})
    for number, id in enumerate(hurt):
        faults.append([{"job": id, "stage": dice.choice(LONG), "kind": "engine_dies"}, {"job": id, "stage": dice.choice(ASKING), "kind": "no_model"},
                       {"job": id, "stage": dice.choice(order[2:]), "kind": "crash", "moment": "before", "zeros": True}][number % 3])
    return faults


# ---- The orchestrator that has bad luck. Runs in a process of its own. ----

class Fate:
    def __init__(self, folder):
        self.path, self.jobs = folder / "faults.json", folder / "jobs"

    def strikes(self, job, stage, kind, moment=None):
        """Takes the fault from the list, so that it happens once."""
        faults = read_json(self.path)
        for fault in faults:
            if not fault.get("done") and (fault["job"], fault["stage"], fault["kind"], fault.get("moment")) == (job, stage, kind, moment):
                fault["done"] = True
                write_json(self.path, faults)
                return fault

    def die(self, fault):
        if fault.get("zeros"):  # What a power cut can do to files that were just written.
            done = [p for p in (self.jobs / fault["job"] / runner.RECORDS).glob("*.json") if read_json(p)["outputs"]]
            newest = max(done, key=lambda p: p.stat().st_mtime_ns)
            for path in [*read_json(newest)["outputs"]][:2]:
                file = self.jobs / fault["job"] / path
                file.write_bytes(bytes(file.stat().st_size))
        os.kill(os.getpid(), getattr(signal, "SIGKILL", signal.SIGTERM))


class UnluckyLlm(FakeLlm):
    away = 0

    def generate_json(self, *given, **more):
        if self.away:
            self.away -= 1
            raise Unavailable("The model's server is being restarted.")
        return super().generate_json(*given, **more)


def work(animator, folder):
    fate, dice = Fate(folder), random.Random()
    made = settings(animator, folder)
    llm = UnluckyLlm(read_json(ROOT / "orchestrator/tests/answers.json"))
    worker = control.Worker(made, control.Desk(made).store, llm=llm)

    def unlucky(stage, run):
        def go(ctx):
            fault = fate.strikes(ctx.id, stage, "crash", "before")
            if fault:
                fate.die(fault)
            if fate.strikes(ctx.id, stage, "no_model"):
                llm.away = 2
            fault = fate.strikes(ctx.id, stage, "crash", "during")
            if fault:
                threading.Timer(dice.uniform(2, 15) if stage in LONG else dice.uniform(0, 0.3), fate.die, [fault]).start()
            if fate.strikes(ctx.id, stage, "engine_dies"):
                ctx.engine.do("engine.info")
                threading.Timer(dice.uniform(0.5, 4), ctx.engine.process.kill).start()
            run(ctx)
            fault = fate.strikes(ctx.id, stage, "crash", "after")
            if fault:
                fate.die(fault)
        return go

    move = runner.replace

    def unlucky_move(source, target):
        move(source, target)
        fault = fate.strikes(worker.now, worker.store.job(worker.now)["current_stage"], "crash", "while_keeping")
        if fault:
            fate.die(fault)

    # A video avoids the colours of the last ones. Here all have to look the same, so that they can be compared.
    for name in ("look", "fallback"):
        setattr(stages.stylist, name, lambda *given, choose=getattr(stages.stylist, name): choose(*given[:-1]))
    runner.replace = unlucky_move
    for stage in stages.STAGES:
        stage.run = unlucky(stage.id, stage.run)
    assert worker.start(), "another orchestrator is running"
    while True:
        time.sleep(1)


# ---- The test ----

def soak(animator, folder, count, seed):
    desk = control.Desk(settings(animator, folder))
    ids = [desk.submit(TOPICS[i % len(TOPICS)], format="vertical" if i % 5 == 1 else "wide")["id"] for i in range(count)]
    formats = {id: desk.job(id)["brief"]["format"] for id in ids}
    calm = {next(id for id in ids if formats[id] == each) for each in set(formats.values())}
    write_json(folder / "faults.json", plan(ids, calm, random.Random(seed)))
    starts, begun, told, child = 0, time.monotonic(), set(), None
    try:
        while any(desk.job(id)["state"] in ("queued", "running") for id in ids):
            if child is None or child.poll() is not None:
                starts += 1
                assert starts < 10 * count, "it crashes more often than planned"
                child = subprocess.Popen([sys.executable, str(Path(__file__).resolve()), animator, "--work", str(folder)])
            for id in ids:
                job = desk.job(id)
                if job["state"] not in ("queued", "running") and id not in told:
                    told.add(id)
                    print(f"{len(told):>3} of {count}  {formats[id]:<8}  {job['state']}  after {time.monotonic() - begun:.0f} s", flush=True)
            time.sleep(0.5)
    finally:
        if child:
            child.kill()
            child.wait()

    first = {}
    for id in ids:
        job, root = desk.job(id), desk.config.jobs / id
        assert job["state"] == "completed", (id, [e["message"] for e in desk.store.events(0, id)][-8:], [(e["data"] or {}).get("trace") for e in desk.store.events(0, id, severity="error")][-1:])
        assert all(stage["status"] == "completed" for stage in job["stages"]) and not problems(job, "job")
        report = read_json(root / "reports/production_report.json")
        assert not problems(report, "production_report") and all(check["passed"] for check in report["checks"]) and 40000 <= report["duration_ms"] <= 60000
        for output in report["outputs"]:
            assert file_digest(root / output["path"]) == output["sha256"], (id, output["path"])
        assert not (root / runner.OUT).exists() and not list(root.rglob("*.tmp")), "something half-made is left"
        if id in calm:
            assert all(row["result"] == "completed" for row in desk.store.rows("SELECT result FROM attempts WHERE job = ?", id)), "this one was to be left alone"
        first.setdefault(formats[id], report["frames_hash"])
        assert report["frames_hash"] == first[formats[id]], f"{id} looks different from the video that was not interrupted"
    faults = read_json(folder / "faults.json")
    assert all(fault.get("done") for fault in faults), [fault for fault in faults if not fault.get("done")]
    crashed = {f["stage"] for f in faults if f["kind"] == "crash"}
    assert count < 10 or crashed == {s.id for s in stages.STAGES}
    interrupted = desk.store.rows("SELECT COUNT(*) AS n FROM attempts WHERE result = 'interrupted'")[0]["n"]
    size = sum(p.stat().st_size for p in (folder / "jobs").rglob("*") if p.is_file())
    print(f"ok    {count} videos in {time.monotonic() - begun:.0f} s. The orchestrator died {starts - 1} times, {interrupted} attempts were cut off, {len(faults)} faults in all. {size / count / 1e6:.0f} MB for each job.")
    desk.store.close()


def main():
    options = argparse.ArgumentParser()
    options.add_argument("animator")
    options.add_argument("--jobs", type=int, default=10)
    options.add_argument("--seed", type=int, default=1)
    options.add_argument("--folder", type=Path)
    options.add_argument("--work", type=Path, help=argparse.SUPPRESS)
    given = options.parse_args()
    animator = str(Path(given.animator).resolve())
    if given.work:
        work(animator, given.work)
    if given.folder:
        given.folder.mkdir(parents=True, exist_ok=False)
        return soak(animator, given.folder.resolve(), given.jobs, given.seed)
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as temporary:
        soak(animator, Path(temporary).resolve(), given.jobs, given.seed)


if __name__ == "__main__":
    main()

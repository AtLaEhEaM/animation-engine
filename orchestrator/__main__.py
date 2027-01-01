"""The command line of the orchestrator.

    python -m orchestrator doctor                    what is ready and what is missing
    python -m orchestrator run "How recursion works" makes a video and waits for it
    python -m orchestrator serve                     works on the queue and serves the web interface
    python -m orchestrator job submit|list|show|logs|pause|resume|cancel|retry|regenerate|approve|reject|rerender
"""
import argparse, json, sys, time
from pathlib import Path

from . import config, kinds
from .agents.stylist import SCHEMES
from .control import Desk, Refused, Worker, doctor, lock_of


def show(job, full=False):
    done = sum(stage["status"] == "completed" for stage in job["stages"])
    now = next((stage for stage in job["stages"] if stage["status"] == "running" or stage["activity"] == "waiting_for_approval"), None)
    print(f"{job['id']}  {job['state']:<17} {done:2}/16  {job['title']}")
    if not full:
        return
    print(f"  folder: {job['directory']}")
    for stage in job["stages"]:
        count = stage.get("progress")
        note = (f"  {count['done']} of {count['total']} {count['unit']}" if count and stage is now else "") + (f"  {stage['activity'].replace('_', ' ')}" if stage is now else "")
        print(f"  {stage['id']:<19} {stage['status']}{note}")
        for error in stage.get("errors", []):
            print(f"      {error['code']}: {error['message']}")


def follow(desk, ids, worker=None):
    """Prints what happens until the jobs need nobody or somebody."""
    seen = desk.store.events(limit=1, newest=True)
    after = seen[0]["number"] if seen else 0
    try:
        while True:
            busy = any(desk.job(id)["state"] in ("queued", "running") for id in ids)
            for event in desk.store.events(after):
                after = event["number"]
                if event["job"] in ids and event["component"] != "model":
                    print(f"{'  ! ' if event['severity'] != 'info' else '    '}{event['message'][:500]}", flush=True)
            if not busy:
                return
            time.sleep(0.5)
    except KeyboardInterrupt:
        print("Stopping. What is finished is kept: python -m orchestrator serve goes on with it.", flush=True)
    finally:
        if worker:
            worker.stop()


def main():
    options = argparse.ArgumentParser(prog="python -m orchestrator", description="Turns topics into finished videos.")
    options.add_argument("--config", help="a settings file. By default config.json in the engine's folder, or config.example.json")
    commands = options.add_subparsers(dest="command", required=True)
    commands.add_parser("doctor", help="tells what is ready and what is missing")
    commands.add_parser("serve", help="works on the queue and serves the web interface")

    def brief(parser):
        parser.add_argument("topic", nargs="+", help="what the video is about. Several topics make several videos, one after the other")
        parser.add_argument("--vertical", action="store_true", help="1080 x 1920 instead of 1920 x 1080")
        parser.add_argument("--detail", action="append", default=[], help="a wish for the script. May be given several times")
        parser.add_argument("--audience", help="for whom. By default beginner programmers")
        parser.add_argument("--notes", help="a text file with the facts or the material for it")
        parser.add_argument("--kind", choices=list(kinds.KINDS), help="by default roast, the absurd accusation. " + "; ".join(f"{id}: {each['about'].lower()}" for id, each in kinds.KINDS.items()))
        parser.add_argument("--form", help="with --kind own: your description of this kind of video")
        parser.add_argument("--length", type=float, default=kinds.DEFAULT_LENGTH / 1000, metavar="SECONDS", help=f"from {kinds.SHORTEST // 1000} to {kinds.LONGEST // 1000}. By default about a minute")
        parser.add_argument("--cast", choices=list(kinds.CASTS), help="; ".join(f"{id}: {label.lower()}" for id, label in kinds.CASTS.items()))
        parser.add_argument("--swearing", action=argparse.BooleanOptionalAction, help="by default only in the absurd accusation")
        parser.add_argument("--true", action=argparse.BooleanOptionalAction, help="whether everything has to be true. By default not in a story and in a kind of your own")
        parser.add_argument("--scheme", choices=list(SCHEMES), help="the colours. By default the model chooses")
        parser.add_argument("--music", choices=list(kinds.MUSIC), help="by default upbeat")
        parser.add_argument("--approve", action="append", choices=["script", "storyboard", "preview", "final"], help="wait for your approval here. May be given several times")

    run = commands.add_parser("run", help="makes videos and waits for them")
    brief(run)
    actions = commands.add_parser("job", help="works with the jobs in the queue").add_subparsers(dest="action", required=True)
    brief(actions.add_parser("submit", help="puts videos in the queue"))
    listing = actions.add_parser("list", help="shows the jobs")
    listing.add_argument("--state")
    for name, text in (("show", "shows how far a job is"), ("logs", "shows what happened"), ("pause", "stops a job after its current stage"), ("resume", "goes on with a job"), ("cancel", "stops a job"), ("rerender", "renders the project again, after a change by hand"), ("download", "makes the finished video without its sound effects or music"),
                       ("retry", "does a stage again"), ("regenerate", "makes a new picture for a chunk"), ("approve", "lets a job go on"), ("reject", "sends work back with a comment")):
        each = actions.add_parser(name, help=text)
        each.add_argument("id")
        if name == "retry":
            each.add_argument("stage", nargs="?", help="by default the one that failed")
        if name == "regenerate":
            each.add_argument("chunk")
        if name in ("approve", "reject"):
            each.add_argument("checkpoint", choices=["script", "storyboard", "preview", "final"])
        if name in ("regenerate", "reject"):
            each.add_argument("--comment", help="what should be different")
        if name == "reject":
            each.add_argument("--chunk", help="only the picture of this chunk")
        if name == "download":
            each.add_argument("--no-sounds", action="store_true", help="without sound effects")
            each.add_argument("--no-music", action="store_true", help="without background music")
        if name == "logs":
            each.add_argument("--full", action="store_true", help="also the prompts and answers of the model")
    given = options.parse_args()
    settings = config.load(given.config)

    if given.command == "doctor":
        found = doctor(settings)
        for name, fine, text in found:
            print(f"{'ok     ' if fine else 'MISSING'}  {name}: {text}")
        sys.exit(not all(fine for _, fine, _ in found))

    desk = Desk(settings)

    def submit():
        try:
            notes = Path(given.notes).read_text("utf-8") if given.notes else None
        except (OSError, ValueError) as error:
            sys.exit(f"The notes cannot be read: {error}")
        chosen = {name: getattr(given, name) for name in ("kind", "form", "true", "cast", "swearing", "scheme", "music")}
        return [desk.submit(topic, given.detail, given.audience, "vertical" if given.vertical else "wide", round(given.length * 1000), given.approve, notes=notes, **chosen)["id"] for topic in given.topic]

    if given.command == "serve":
        from .api.server import serve
        worker = Worker(settings, desk.store)
        if not worker.start():
            sys.exit("Another orchestrator is running already.")
        try:
            serve(desk, worker)
        finally:
            print("Stopping. A running job goes on at the next start.", flush=True)
            worker.stop()
    elif given.command == "run":
        worker = Worker(settings, desk.store)
        ids = submit()
        follow(desk, ids, worker if worker.start() else None)  # If the orchestrator runs already, it does the job.
        jobs = [desk.job(id) for id in ids]
        for job in jobs:
            show(job, job["state"] != "completed")
            if job["state"] == "completed":
                print(f"  {settings.jobs / job['id'] / 'final/video.mp4'}")
        sys.exit(any(job["state"] != "completed" for job in jobs))
    elif given.action == "submit":
        for id in submit():
            show(desk.job(id))
        if not lock_of(settings).held():
            print("Nobody works on the queue yet. Start: python -m orchestrator serve")
    elif given.action == "list":
        for job in desk.store.jobs(given.state):
            show(job)
    elif given.action == "show":
        show(desk.job(given.id), True)
        waits = desk.store.open_question(given.id)
        if waits:
            print(f"  It waits for you: job approve {given.id} {waits}, or job reject {given.id} {waits} --comment \"...\"")
    elif given.action == "logs":
        desk.job(given.id)
        for event in desk.store.events(0, given.id, limit=100000):
            print(f"{event['time']} {event['severity']:<7} {event['stage'] or '':<18} {event['message']}")
            if given.full and event["data"]:
                print("    " + "\n    ".join(json.dumps(event["data"], indent=2, ensure_ascii=False).replace("\\n", "\n").splitlines()))
    elif given.action == "download":
        print(settings.jobs / given.id / desk.download(given.id, not given.no_sounds, not given.no_music))
    else:
        more = {name: getattr(given, name) for name in ("stage", "chunk", "checkpoint", "comment") if getattr(given, name, None) is not None}
        show(getattr(desk, given.action)(given.id, **more), True)


if __name__ == "__main__":
    try:
        main()
    except Refused as error:
        sys.exit(str(error))

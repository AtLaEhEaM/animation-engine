"""An MCP server for the animation engine: a thin layer over `animator serve`, and over the queue of video jobs.

Usage: python orchestrator/mcp/server.py --workspace <folder for projects> [--engine <animator>] [--allow read,write_project,render]

Needs: pip install -r orchestrator/requirements.txt

The tools are read from the engine's own capability manifest, so nothing about animation is written down here. All
this file adds is what MCP needs: a preview comes back as a picture, and a tool that waits for a render answers after
a while even if the render is not finished, because clients give up on slow calls.
"""
import argparse, asyncio, base64, json, os, sys
from contextlib import asynccontextmanager
from pathlib import Path

from mcp import types
from mcp.server import Server
from mcp.server.stdio import stdio_server

HOME = Path(__file__).resolve().parent.parent.parent
PATIENCE = 25  # Seconds a tool waits for a render.
INSTRUCTIONS = """Makes animated educational videos. A project is a folder with project.json (what exists) and a timeline (what
happens when). Paths of projects are relative to the workspace.

1. get_engine_info shows the workspace, project templates and sections of the capability manifest.
2. create_project makes a valid project. Edit its two JSON files with your own file tools.
3. Look things up before using them: get_schema for project and timeline, get_capabilities with a section and id,
   get_character_actions, list_scenes, list_assets. Never guess a name; every example in the manifest works.
4. validate_project after every edit. Errors name the file, line and a suggestion. Read warnings too.
5. preview_frame at a few moments of every shot, and look at the pictures.
6. render_preview, then render_final. If the answer says "started", call inspect_render until "running" is false.

To have a video made from nothing but a topic, use submit_job and then get_job_status. Local models write and plan it,
which takes a while.

If a render was interrupted, start it again: finished chunks are reused. AGENTS.md in the engine's folder has more."""


class Engine:
    """One `animator serve` process, started when it is first needed and again if it has died."""

    def __init__(self, command, workspace):
        self.command, self.workspace = command, workspace
        self.process = None
        self.reader = None
        self.last_id = 0
        self.waiting = {}  # Answers by request.
        self.renders = {}  # The end of each render, by its ID.
        self.starting = asyncio.Lock()

    async def start(self):
        async with self.starting:
            if self.process and self.process.returncode is None and not self.reader.done():
                return
            self.process = await asyncio.create_subprocess_exec(*self.command, cwd=self.workspace, stdin=asyncio.subprocess.PIPE, stdout=asyncio.subprocess.PIPE, limit=1 << 28)
            self.reader = asyncio.create_task(self.read(self.process))

    async def read(self, process):
        while line := await process.stdout.readline():
            message = json.loads(line)
            if message.get("method") == "render.finished":
                self.ending(message["params"]["render_id"]).set_result(message["params"])
            elif message.get("id") in self.waiting:
                self.waiting.pop(message["id"]).set_result(message)
        lost = ConnectionError("The engine stopped unexpectedly. Try again; finished chunks of a render are kept.")
        for future in [*self.waiting.values(), *self.renders.values()]:
            if not future.done():
                future.set_exception(lost)
                future.exception()  # Nobody may be waiting for it.
        self.waiting.clear()

    def ending(self, render_id):
        if render_id not in self.renders:
            self.renders[render_id] = asyncio.get_running_loop().create_future()
        return self.renders[render_id]

    async def call(self, method, params):
        await self.start()
        self.last_id += 1
        answer = self.waiting[self.last_id] = asyncio.get_running_loop().create_future()
        self.process.stdin.write(json.dumps({"jsonrpc": "2.0", "id": self.last_id, "method": method, "params": params}).encode() + b"\n")
        await self.process.stdin.drain()
        message = await answer
        if "error" in message:
            raise ValueError(message["error"]["message"])
        return message["result"]

    async def end_of(self, render_id):
        """The result of a render that this process started, or None if it takes longer than MCP clients wait."""
        try:
            return await asyncio.wait_for(asyncio.shield(self.ending(render_id)), PATIENCE)
        except TimeoutError:
            return None

    async def close(self):
        if self.process and self.process.returncode is None:
            self.process.stdin.close()  # It stops a running render and ends.
            await self.process.wait()


def job_tools(settings):
    """The tools for video jobs: name, what it does, its parameters and the action. They write into the same queue as the
    command line and the web interface; `python -m orchestrator serve` does the work."""
    sys.path.append(str(HOME))
    from orchestrator import config, kinds
    from orchestrator.agents.stylist import SCHEMES
    from orchestrator.control import Desk, lock_of
    from orchestrator.pipeline.stages import CHECKPOINTS, STAGES
    desk = None

    def on_desk(action):
        def run(given):
            nonlocal desk
            desk = desk or Desk(config.load(settings))
            data = action(desk, **given)
            if "state" in data and data["state"] in ("queued", "running") and not lock_of(desk.config).held():
                data["hint"] = "Nobody works on the queue. A person has to start: python -m orchestrator serve"
            return data
        return run

    def short(job):
        stages = {stage["id"]: stage["status"] for stage in job["stages"]}
        return {key: job[key] for key in ("id", "title", "state", "current_stage", "directory") if key in job} | {"stages_done": list(stages.values()).count("completed"), "stages": stages}

    def status(desk, id):
        job = desk.job(id)
        now = next((stage for stage in job["stages"] if stage["status"] == "running"), None)
        return {**short(job), "now": {key: now[key] for key in ("id", "activity", "attempt", "progress") if key in now} if now else None, "waits_for": desk.store.open_question(id),
                "errors": [error for stage in job["stages"] for error in stage.get("errors", [])], "video": f"{job['directory']}/final/video.mp4" if job["state"] == "completed" else None}

    text = lambda description, **more: {"type": "string", "description": description, **more}
    id = {"id": text("The job's ID, job_...")}
    comment = {"comment": text("What should be different.")}
    checkpoint = {"checkpoint": text("What the job waits for.", enum=list(CHECKPOINTS.values()))}
    tools = [
        ("submit_job", "Puts a new video in the queue: a topic goes in, a finished video comes out. Any subject and any kind: explanations, stories, lists, instructions, product clips, or a kind described in your own words.", ["topic"],
         {"topic": text("What the video is about."), "details": {"type": "array", "items": {"type": "string"}, "description": "Wishes for the script."}, "audience": text("For whom. By default beginner programmers."), "format": text("wide is 1920 x 1080, vertical is 1080 x 1920.", enum=["wide", "vertical"]),
          "notes": text("Facts or material for it, up to 6000 letters."),
          "kind": text("By default roast. " + " ".join(f"{id}: {each['about']}." for id, each in kinds.KINDS.items()), enum=list(kinds.KINDS)), "form": text("With kind own: a description of this kind of video."),
          "duration_ms": {"type": "integer", "minimum": kinds.SHORTEST, "maximum": kinds.LONGEST, "description": "How long, about. By default about a minute."},
          "cast": text("Who is in it. " + " ".join(f"{id}: {label}." for id, label in kinds.CASTS.items()), enum=list(kinds.CASTS)), "true": {"type": "boolean", "description": "Whether everything in it has to be true."},
          "swearing": {"type": "boolean", "description": "By default only in a roast."}, "scheme": text("The colours. By default the model chooses.", enum=list(SCHEMES)), "music": text("By default upbeat.", enum=list(kinds.MUSIC)),
          "approvals": {"type": "array", "items": {"type": "string", "enum": list(CHECKPOINTS.values())}, "description": "Where a person wants to look before it goes on."}}, lambda desk, **given: short(desk.submit(**given)), False),
        ("list_jobs", "The jobs, newest first.", [], {"state": text("Only jobs in this state.")}, lambda desk, state=None: {"jobs": [short(job) for job in desk.store.jobs(state, 50)]}, True),
        ("get_job_status", "How far a job is, what it does now, what it waits for and its errors.", ["id"], id, status, True),
        ("get_logs", "What happened in a job, newest last.", ["id"], {**id, "severity": text("Only these.", enum=["info", "warning", "error"]), "limit": {"type": "integer", "minimum": 1, "maximum": 200}},
         lambda desk, id, severity=None, limit=50: {"events": [{key: event[key] for key in ("time", "severity", "stage", "message")} for event in (desk.job(id), desk.store.events(0, id, None, severity, limit, True))[1]]}, True),
        ("pause_job", "Stops a job after its current stage. What is finished is kept.", ["id"], id, lambda desk, id: short(desk.pause(id)), False),
        ("resume_job", "Goes on with a paused, failed or cancelled job.", ["id"], id, lambda desk, id: short(desk.resume(id)), False),
        ("cancel_job", "Stops a job.", ["id"], id, lambda desk, id: short(desk.cancel(id)), False),
        ("retry_job", "Does a stage of a job again, and what depends on it.", ["id"], {**id, "stage": text("By default the stage that failed.", enum=[stage.id for stage in STAGES])}, lambda desk, id, stage=None: short(desk.retry(id, stage)), False),
        ("regenerate_job_chunk", "Makes a new picture for one chunk of a job and renders the video again.", ["id", "chunk"], {**id, "chunk": text("For example chunk_03."), **comment}, lambda desk, **given: short(desk.regenerate(**given)), False),
        ("download_job", "Gives the finished video of a job as a file, without its sound effects or its music if they are not wanted. Voices always stay.", ["id"], {**id, "sounds": {"type": "boolean", "description": "With sound effects. By default true."}, "music": {"type": "boolean", "description": "With background music. By default true."}},
         lambda desk, id, sounds=True, music=True: {"video": f"{desk.job(id)['directory']}/{desk.download(id, sounds, music)}"}, False),
        ("reject_job", "Sends the work back that a job wants approved, with a comment.", ["id", "checkpoint", "comment"], {**id, **checkpoint, **comment, "chunk": text("Only the picture of this chunk.")}, lambda desk, **given: short(desk.reject(**given)), False)]
    # There is no tool to approve: approvals are there so that a person looks.
    return {name: (types.Tool(name=name, description=about, input_schema={"type": "object", "additionalProperties": False, "required": needed, "properties": fields},
                              annotations=types.ToolAnnotations(read_only_hint=reads, destructive_hint=False, open_world_hint=False)), on_desk(action)) for name, about, needed, fields, action, reads in tools}


def make_server(engine, jobs):
    operations = {}

    async def load():
        if not operations:
            manifest = await engine.call("engine.capabilities", {"section": "operations"})
            operations.update({o["mcp_tool"]: o for o in manifest["data"]["operations"] if "mcp_tool" in o})
        return operations

    async def list_tools(context, params):
        return types.ListToolsResult(tools=[
            types.Tool(name=name, description=o["description"], input_schema=o["params_schema"],
                       annotations=types.ToolAnnotations(read_only_hint=o["access"] == "read", destructive_hint=False, open_world_hint=False))
            for name, o in (await load()).items()] + [tool for tool, _ in jobs.values()])

    async def call_job_tool(name, given):
        from jsonschema import Draft7Validator
        from orchestrator.control import Refused
        tool, action = jobs[name]
        wrong = [error.message for error in Draft7Validator(tool.input_schema).iter_errors(given)]
        if wrong:
            return answer({"ok": False, "message": "; ".join(wrong)})
        try:
            return answer({"ok": True, "data": await asyncio.to_thread(action, given)})
        except (Refused, SystemExit) as error:
            return answer({"ok": False, "message": str(error)})

    async def call_tool(context, params):
        if params.name in jobs:
            return await call_job_tool(params.name, params.arguments or {})
        operation = (await load()).get(params.name)
        if not operation:
            return answer({"ok": False, "message": f"There is no tool called {params.name}."})
        given = params.arguments or {}
        try:
            result = await engine.call(operation["name"], given)
            data = result.get("data", {})
            if data.get("started"):
                result = await engine.end_of(result["render_id"]) or result
            elif operation["name"] == "render.inspect" and data.get("running") and result["render_id"] in engine.renders:
                await engine.end_of(result["render_id"])
                result = await engine.call(operation["name"], given)
        except (ValueError, OSError) as error:
            return answer({"ok": False, "message": str(error)})
        pictures = []
        if operation["name"] == "scene.preview" and result["ok"]:
            file = engine.workspace / given["project"] / result["outputs"][0]["path"]
            pictures.append(types.ImageContent(type="image", data=base64.b64encode(file.read_bytes()).decode(), mime_type="image/png"))
        return answer(result, pictures)

    def answer(result, pictures=()):
        text = json.dumps(result, ensure_ascii=False, separators=(",", ":"))
        return types.CallToolResult(content=[types.TextContent(type="text", text=text), *pictures], is_error=not result["ok"])

    @asynccontextmanager
    async def lifespan(server):
        try:
            yield
        finally:
            await engine.close()

    return Server("animation-engine", instructions=INSTRUCTIONS, lifespan=lifespan, on_list_tools=list_tools, on_call_tool=call_tool)


async def serve(options):
    engine = Engine([str(options.engine), "--workspace", ".", "--allow", options.allow, "--renderer", options.renderer, "serve"], options.workspace)
    server = make_server(engine, job_tools(options.config) if options.jobs else {})
    async with stdio_server() as (incoming, outgoing):
        await server.run(incoming, outgoing, server.create_initialization_options())


def main():
    program = HOME / "engine/bin" / ("animator.exe" if os.name == "nt" else "animator")
    options = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    options.add_argument("--workspace", type=Path, required=True, help="the folder in which projects are made. It is created if needed")
    options.add_argument("--engine", type=Path, default=program, help="the animator program")
    options.add_argument("--allow", default="read,write_project,render", help="access classes, separated by commas")
    options.add_argument("--renderer", default="auto", choices=["auto", "gpu", "cpu"])
    options.add_argument("--config", help="the settings file for video jobs. By default config.json in the engine's folder")
    options.add_argument("--no-jobs", dest="jobs", action="store_false", help="without the tools for video jobs")
    options = options.parse_args()
    if not options.engine.is_file():
        sys.exit(f"There is no engine at {options.engine}. Build it first, or pass --engine.")
    options.engine = options.engine.resolve()
    options.workspace.mkdir(parents=True, exist_ok=True)
    options.workspace = options.workspace.resolve()
    asyncio.run(serve(options))


if __name__ == "__main__":
    main()

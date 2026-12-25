"""An MCP server for the animation engine: a thin layer over `animator serve`.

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


def make_server(engine):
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
            for name, o in (await load()).items()])

    async def call_tool(context, params):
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
    server = make_server(engine)
    async with stdio_server() as (incoming, outgoing):
        await server.run(incoming, outgoing, server.create_initialization_options())


def main():
    program = HOME / "engine/bin" / ("animator.exe" if os.name == "nt" else "animator")
    options = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    options.add_argument("--workspace", type=Path, required=True, help="the folder in which projects are made. It is created if needed")
    options.add_argument("--engine", type=Path, default=program, help="the animator program")
    options.add_argument("--allow", default="read,write_project,render", help="access classes, separated by commas")
    options.add_argument("--renderer", default="auto", choices=["auto", "gpu", "cpu"])
    options = options.parse_args()
    if not options.engine.is_file():
        sys.exit(f"There is no engine at {options.engine}. Build it first, or pass --engine.")
    options.engine = options.engine.resolve()
    options.workspace.mkdir(parents=True, exist_ok=True)
    options.workspace = options.workspace.resolve()
    asyncio.run(serve(options))


if __name__ == "__main__":
    main()

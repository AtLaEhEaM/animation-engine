"""Uses the MCP server as an agent's client does: over its standard input and output.

Usage: python mcp_test.py <animator>        Videos are left out without FFmpeg, unless AE_REQUIRE_FFMPEG is set.
"""
import asyncio, base64, json, os, shutil, sys, tempfile
from pathlib import Path

try:
    from mcp import Client, StdioServerParameters
except ImportError:
    assert not os.environ.get("AE_REQUIRE_MCP"), "the package mcp is missing"
    print("skipped: no package mcp")
    sys.exit(0)

ROOT = Path(__file__).resolve().parent.parent.parent
HAS_FFMPEG = bool(shutil.which("ffmpeg")) or any((ROOT / "tools/ffmpeg/bin").glob("ffmpeg*"))
assert HAS_FFMPEG or not os.environ.get("AE_REQUIRE_FFMPEG"), "FFmpeg is missing"


async def main():
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as temporary:
        workspace = Path(temporary) / "new folder"
        command = [str(ROOT / "orchestrator/mcp/server.py"), "--workspace", str(workspace), "--engine", sys.argv[1], "--renderer", "cpu"]
        async with Client(StdioServerParameters(command=sys.executable, args=command)) as client:
            tools = {tool.name: tool for tool in (await client.list_tools()).tools}
            # The list in SPEC.md section 10.1.
            assert {"get_engine_info", "get_capabilities", "get_schema", "list_scenes", "get_character_actions", "list_assets", "create_project", "inspect_project", "validate_project",
                    "preview_frame", "render_preview", "render_final", "regenerate_chunk", "inspect_render", "cancel_render"} <= set(tools), tools.keys()
            assert tools["validate_project"].annotations.read_only_hint and not tools["create_project"].annotations.read_only_hint

            async def call(name, ok=True, **arguments):
                result = await client.call_tool(name, arguments)
                envelope = json.loads(result.content[0].text)
                assert envelope["ok"] == ok and bool(result.is_error) == (not ok), envelope
                return envelope, result.content[1:]

            info, _ = await call("get_engine_info")
            assert Path(info["data"]["workspace"]) == workspace.resolve()
            await call("create_project", project="demo")
            assert (workspace / "demo/project.json").exists()
            await call("validate_project", project="demo")
            shown, pictures = await call("preview_frame", project="demo", at_ms=4200, profile="draft")
            assert base64.b64decode(pictures[0].data)[:4] == b"\x89PNG" and shown["data"]["shot"] == "shot_02"
            wrong, _ = await call("validate_project", ok=False, project="../..")
            assert wrong["errors"][0]["code"] == "E_PATH_FORBIDDEN"
            wrong, _ = await call("render_final", ok=False, project="demo", ffmpeg="calc.exe")
            assert wrong["errors"][0]["code"] == "E_PARAMS"
            await call("no_such_tool", ok=False)
            if HAS_FFMPEG:
                made, _ = await call("render_preview", project="demo", profile="draft")
                while "started" in made["data"] or made["data"].get("running"):  # A slow computer.
                    made, _ = await call("inspect_render", project="demo")
                assert list((workspace / "demo/previews").glob("*.mp4"))
                assert not list((workspace / "demo/previews").glob("*.srt")), "nobody speaks, so there is nothing to write down"
    print("ok")


asyncio.run(main())

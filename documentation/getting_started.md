# Getting started

Agents: read [AGENTS.md](../AGENTS.md) instead. This page is for people.

The easiest way to make a video from a topic is the [dashboard](dashboard.md): double-click `start-dashboard.cmd`. The rest of this page is for the command line.

## Get the engine

Build it as the [README](../README.md) says, or download `animator-windows-x64` from a finished run under Actions on GitHub and unpack it. Both give a folder with `engine/bin/animator`, `templates`, `assets`, `examples` and this documentation. Then fetch FFmpeg once, which needs Python:

```
python tools\get_ffmpeg.py
```

On Linux, [one command](linux.md) installs everything. Write `engine/bin/animator` and forward slashes below.

## Make a first video

```
engine\bin\animator project create jobs\first --template lesson
engine\bin\animator scene preview jobs\first --window
engine\bin\animator render final jobs\first
```

The first command makes a folder with two JSON files, the second shows it in a window, where the arrow keys move through time and R reloads the files after an edit, and the third writes `jobs\first\final\video.mp4`. `jobs` is ignored by Git.

A project is described in [animation](animation.md). For parts to copy, see the [cookbook](cookbook/README.md) and `examples/`.

## Make a video from a topic

See [the production pipeline](pipeline.md). In short, with a language model as a GGUF file in the folder that `llm.model_folder` names in the settings:

```
pip install -r orchestrator\requirements.txt
python tools\get_kokoro.py
python tools\get_llama.py
python -m orchestrator doctor
python -m orchestrator run "How recursion works"
```

## MCP

With the MCP server, an AI program such as Claude Desktop or Claude Code can use the engine as tools and sees previews as pictures. It needs Python 3.10 or newer:

```
pip install -r orchestrator\requirements.txt
```

Then add this to the program's MCP settings, with your own folders:

```json
{
  "mcpServers": {
    "animation-engine": {
      "command": "python",
      "args": ["C:\\animation-engine\\orchestrator\\mcp\\server.py", "--workspace", "C:\\animation-engine\\jobs"]
    }
  }
}
```

Every project must be inside the workspace. The agent also needs a way to edit files there. To allow only looking, add `"--allow", "read"`.

## Use it from another program

`animator serve` reads JSON-RPC 2.0 requests from standard input, one per line, and writes answers to standard output. Methods, parameters and answers are the [operations](reference/operations.md):

```
{"jsonrpc": "2.0", "id": 1, "method": "project.validate", "params": {"project": "jobs/first"}}
```

A render answers at once with `"started": true` and a `render_id`. Then come `render.progress` notifications and at the end `render.finished` with the whole result. It ends when its input ends, which also stops a render.

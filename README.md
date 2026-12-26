# Animation Engine

A deterministic 2D animation engine for videos made by AI agents. A project is a folder of JSON and media;
the engine turns it into exactly the same frames every time. [SPEC.md](SPEC.md) describes the whole system.

**Status: Phase 7 of 9.** One topic goes in and a finished video comes out, made by models that run on your own
computer. The engine loads and checks projects and draws any moment of them: the studio,
shapes, sprites, text, layers and parents, moved by tweens, keyframes, sets and presets, and Balthazar and the
octopus, who walk, float, talk, gesture and react. They are drawn from shapes in their rigs, in a comic style
with ink lines and hatching. Code, terminals, diagrams, tables, charts, formulas, arrays and memory are drawn by
sixteen technical components, and the camera moves within shots and between them. Videos are 1920 x 1080 or
vertical, 1080 x 1920. Voices, music and effects are mixed, and
the result is an MP4 file with subtitles. AI agents can use all of it through the command line, JSON-RPC or MCP.
In the dashboard you type a topic, watch the video being made, play it and publish it. There you also dress both characters and choose their voices.

**Agents that make videos start with [AGENTS.md](AGENTS.md)**, people with [getting started](documentation/getting_started.md).

## Build on Windows

You need Visual Studio 2022 or newer with **Desktop development with C++**, which includes CMake and Ninja.
In the **x64 Native Tools Command Prompt**, from this folder:

```
cmake --preset windows
cmake --build --preset windows
ctest --preset windows
```

The first build downloads the libraries and takes several minutes. The program is `engine\bin\animator.exe`.
On Linux with GCC 13 and Ninja, use the preset `linux`. To only use the engine there, see [Install on Linux](documentation/linux.md).

## Use

```
engine\bin\animator info
engine\bin\animator project create jobs\my_video --template lesson
engine\bin\animator project validate examples\studio_frame --human
engine\bin\animator scene preview examples\studio_frame --at 0
engine\bin\animator timeline resolve examples\sprite_movement
engine\bin\animator scene preview examples\character_demo --at 6000
engine\bin\animator scene preview examples\visuals_demo --window
engine\bin\animator scene preview examples\sprite_movement --window
python tools\get_ffmpeg.py
engine\bin\animator render preview examples\memory_leak
engine\bin\animator render final examples\memory_leak
```

Output is one JSON document, or readable text with `--human`. A preview is written to `previews/` in the
project folder. In the window, the arrow keys step through time (with Shift, by a second), R reloads the
files after an edit, and Esc closes it.

## Dashboard

Double-click `start-dashboard.cmd`. The packaged version gets what it needs at the first start; from the source, build the engine first and install the .NET 10 SDK.
See [dashboard](documentation/dashboard.md).

## Agents

`animator capabilities` describes everything a project can use, with schemas and examples. `animator serve` answers JSON-RPC
requests on standard input. `orchestrator/mcp/server.py` offers the same operations as MCP tools; [getting started](documentation/getting_started.md#mcp)
shows how to add it to an AI program. The reference in `documentation/reference` and the cookbook are generated: after a change to the engine's
interface or the examples, run `python tools/gen_docs.py engine/bin/animator`.

## From a topic to a video

```
python -m orchestrator doctor
python -m orchestrator run "How recursion works"
```

A local language model finds the facts, writes and checks the script and plans the pictures; Kokoro speaks it; the
engine draws, mixes and checks the video. [The production pipeline](documentation/pipeline.md) says how to set it up and
what to do when you do not like something.

## Videos

Making a video needs FFmpeg. `tools\get_ffmpeg.py` downloads the pinned build once, for Windows or
Linux (105 to 150 MB). `render preview` makes a half-size video in `previews/`, and `render final` the finished one in
`final/`, with subtitles. The timeline's chunks are drawn one after another and kept, so if the program is stopped,
the same command goes on where it was, and after an edit only the chunks that look different are drawn again.
`render inspect` shows how far a render is, `render cancel` stops it.

The final video is encoded by the graphics card if it can (`--encoder` forces a choice). Run
`python tools\measure_encoders.py examples\memory_leak` once on a new computer to compare the card with the CPU.

`tools\make_voices.py` speaks a project's dialogue with Kokoro's stock voices; its first lines say what it needs.

## Graphics card

Frames are drawn on the graphics card, through Direct3D 12 or Vulkan. Without a usable one the engine says so
and draws on the CPU, which looks the same. `--renderer gpu` or `--renderer cpu` forces the choice.

```
engine\bin\animator gpu-check examples\character_demo --human
```

This draws the same frames both ways and reports whether they match, whether the card repeats itself exactly,
and how long a frame takes. Run it once on a new computer or after a driver update.

## Folders

| Folder | Contents |
|---|---|
| `engine/src` | `core`, `compile` and `rig`, `render` and `audio`, `export`, `registry`, `rpc`, `cli`. Each may use only those before it. |
| `engine/tests`, `tests` | Unit, conformance, fuzz, golden image and command line tests |
| `orchestrator` | Python: the production pipeline (`agents`, `pipeline`, `providers`), its web interface (`api`) and the MCP server |
| `dashboard` | C#: the web pages on this computer |
| `documentation` | Guides, generated reference and cookbook |
| `schemas`, `templates`, `assets` | File formats, project templates, environments, character rigs and theme, fonts and placeholder sprites |
| `examples` | `studio_frame` (every Phase 1 object type), `sprite_movement` (every Phase 2 clip type), `character_demo` (both characters acting and talking), `visuals_demo` (every technical component for lessons, camera action and transition), `vertical_demo` (a vertical video in fast cuts) , `pointer_demo` (a short lesson with all of it together) and `memory_leak` (a finished 52-second video with sound) |
| `tools` | `check_specs.py`, `gen_docs.py`, `check_docs.py`, `bless_golden.py`, `build_shaders.py` (after a change to `gpu_shaders.hlsl`), `make_placeholder_assets.py`, `make_audio_assets.py` (music and effects), `make_voices.py`, `get_kokoro.py`, `get_ffmpeg.py`, `measure_encoders.py` |

If you change how something looks on purpose, run `python tools/bless_golden.py image <engine_tests>` and look
at the images it writes to `tests/golden/diff` before committing.

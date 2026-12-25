# Animation Engine

A deterministic 2D animation engine for videos made by AI agents. A project is a folder of JSON and media;
the engine turns it into exactly the same frames every time. [SPEC.md](SPEC.md) describes the whole system.

**Status: Phase 4 of 9.** The engine loads and checks projects and draws any moment of them: the studio,
shapes, sprites, text, layers and parents, moved by tweens, keyframes, sets and presets, and Balthazar and the
octopus, who walk, float, talk, gesture and react. They are drawn from shapes in their rigs, in a comic style
with ink lines and hatching. Code, terminals, diagrams, tables, charts, formulas, arrays and memory are drawn by
fifteen technical components, and the camera moves within shots and between them. Videos are 1920 x 1080 or
vertical, 1080 x 1920. There is no sound or video file yet: that is Phase 5.

## Build on Windows

You need Visual Studio 2022 or newer with **Desktop development with C++**, which includes CMake and Ninja.
In the **x64 Native Tools Command Prompt**, from this folder:

```
cmake --preset windows
cmake --build --preset windows
ctest --preset windows
```

The first build downloads the libraries and takes several minutes. The program is `engine\bin\animator.exe`.
On Linux with GCC 13 and Ninja, use the preset `linux`.

## Use

```
engine\bin\animator info
engine\bin\animator project validate examples\studio_frame --human
engine\bin\animator scene preview examples\studio_frame --at 0
engine\bin\animator timeline resolve examples\sprite_movement
engine\bin\animator scene preview examples\character_demo --at 6000
engine\bin\animator scene preview examples\visuals_demo --window
engine\bin\animator scene preview examples\sprite_movement --window
```

Output is one JSON document, or readable text with `--human`. A preview is written to `previews/` in the
project folder. In the window, the arrow keys step through time (with Shift, by a second), R reloads the
files after an edit, and Esc closes it.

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
| `engine/src` | `core`, `compile` and `rig`, `render`, `registry`, `cli`. Each may use only those before it. |
| `engine/tests`, `tests` | Unit, conformance, fuzz, golden image and command line tests |
| `schemas`, `templates`, `assets` | File formats, environments, character rigs and theme, fonts and placeholder sprites |
| `examples` | `studio_frame` (every Phase 1 object type), `sprite_movement` (every Phase 2 clip type), `character_demo` (both characters acting and talking), `visuals_demo` (every technical component for lessons, camera action and transition), `vertical_demo` (a vertical video in fast cuts) and `pointer_demo` (a short lesson with all of it together) |
| `tools` | `check_specs.py`, `bless_golden.py`, `build_shaders.py` (after a change to `gpu_shaders.hlsl`), `make_placeholder_assets.py` |

If you change how something looks on purpose, run `python tools/bless_golden.py image <engine_tests>` and look
at the images it writes to `tests/golden/diff` before committing.

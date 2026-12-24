# Animation Engine

A deterministic 2D animation engine for videos made by AI agents. A project is a folder of JSON and media;
the engine turns it into exactly the same frames every time. [SPEC.md](SPEC.md) describes the whole system.

**Status: Phase 1 of 9.** The engine loads and checks projects and draws still frames: the studio, shapes,
sprites, text, layers and parents. Clips are checked but do not move anything yet (Phase 2). Characters and
technical visuals appear as labelled boxes until Phases 3 and 4.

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
engine\bin\animator scene preview examples\studio_frame --window
```

Output is one JSON document, or readable text with `--human`. A preview is written to `previews/` in the
project folder. In the window, the arrow keys step through time (with Shift, by a second), R reloads the
files after an edit, and Esc closes it.

## Folders

| Folder | Contents |
|---|---|
| `engine/src` | `core`, `compile`, `render`, `registry`, `cli`. Each may use only those before it. |
| `engine/tests`, `tests` | Unit, conformance, fuzz, golden image and command line tests |
| `schemas`, `templates`, `assets` | File formats, environments and theme, fonts and placeholder sprites |
| `examples` | `studio_frame` (every Phase 1 object type) and `pointer_demo` (a format sample for later phases) |
| `tools` | `check_specs.py`, `bless_golden.py`, `make_placeholder_assets.py` |

If you change how something looks on purpose, run `python tools/bless_golden.py image <engine_tests>` and look
at the images it writes to `tests/golden/diff` before committing.

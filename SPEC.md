# Animation Engine: technical specification

Version 1.9, 25 December 2026 (Phase 0, updated by Phases 1 to 8 and the GPU renderer). This turns the project blueprint into decisions that a coding agent can implement. Where the two differ, section 2 says so and this document wins. "Must" marks a requirement that a test has to cover.

Files that belong to this specification:

| Path | Contents |
|---|---|
| `schemas/*.schema.json` | 23 JSON Schemas. They are the authority on file shapes; this text explains meaning. |
| `templates/scenes/*.json` | The studio, the concept stage and the floating object stage, with coordinates. `*.portrait.json` are their layouts for vertical videos. |
| `templates/projects/` | What `project create` starts from: `blank`, `lesson` and `vertical` |
| `examples/sprite_movement/` | Five seconds of tweens, keyframes, sets and a preset |
| `templates/characters/*.json` | The rigs of Balthazar and the octopus, with the shapes they are drawn from, without clothes or accessories |
| `templates/wardrobes/*.json` | What each of them can wear and hold, and their standard looks |
| `templates/voices.json` | The stock voices on offer for each of them |
| `examples/character_demo/` | Fourteen seconds in which both characters act and talk, with silent stand-in audio |
| `examples/pointer_demo/` | A valid 12-second project using placeholder art and silent stand-in audio |
| `examples/memory_leak/` | A finished 52-second lesson with voices, music, effects and captions: the exit check of Phase 5 |
| `examples/visuals_demo/` | Thirty seconds with the lesson components and every camera action and transition, cut to a beat, without sound |
| `examples/vertical_demo/` | Eleven seconds of vertical video in fast cuts, with every effect made for that style, without sound |
| `tests/invalid_cases.json` | Edits that break the sample, with the error code each must produce |
| `tests/invalid_cases_engine.json` | More of them, for rules that only the engine checks |
| `tools/check_specs.py` | Checks all of the above. It is the reference for the engine's validator. |

## 1. System shape

```
 agent / user ── CLI ─────────────┐
 agent ── MCP adapter (Python) ───┤
                                  ├─> animator.exe (C++): validate, compile, render, inspect
 orchestrator (Python) ─ JSON-RPC ┘        │ raw frames + mixed WAV
   │  REST + SSE on 127.0.0.1:8090         └─> ffmpeg.exe -> MP4
   ├─ SQLite (jobs, events)
   ├─ local LLM, TTS, image provider
   └─< dashboard (ASP.NET Core, 127.0.0.1:8791)
```

- **Engine**: one executable, `animator`. It knows nothing about AI, jobs or the dashboard.
- **Orchestrator**: owns production jobs, model calls, the asset library and the database.
- **MCP adapter**: a thin Python wrapper over the engine API and the orchestrator API. It contains no animation logic.
- **Dashboard**: calls only the orchestrator's REST API for jobs. The Characters page needs no job, so it runs the engine itself (`animator serve`). Everything works with it switched off.

An animation project is a folder of JSON and media. It can be rendered with the engine alone.

## 2. Decisions

| # | Decision | Why |
|---|---|---|
| D1 | **The GPU draws the frames, through SDL3's GPU interface (Direct3D 12, or Vulkan). Blend2D draws them on the CPU where there is no usable GPU, and is the reference in tests.** DuckMan asked for this on 25 December 2026. Until then Blend2D drew everything. See section 12.1. | SDL's 2D renderer has no antialiasing for curves and shapes, so the GPU runs our own programs, which compute the covered part of each pixel exactly. GPU output varies a little by driver, so one video never mixes backends or graphics cards. About Blend2D: in a test at 1920×1080 (30 rotated sprites, 8 curved strokes, 14 lines of text, 60 frames), Blend2D gave bit-identical output with 1 or 4 threads, with SSE2, SSE4.1 and AVX2 code paths, and with its JIT off. It took 20 ms per frame on one thread. |
| D2 | FreeType is not used. Blend2D reads and draws TrueType and OpenType fonts itself. | One less dependency, and glyphs scale like any other shape. Text is English-only in v1. Add HarfBuzz if complex scripts are ever needed. |
| D3 | A project is two files: `project.json` (what exists) and `timeline.json` (what happens). | The blueprint lists both schemas. Regenerating one chunk then touches only the timeline. |
| D4 | JSON times are whole milliseconds. Internally, time is an `int64` count of 1/705,600,000 s. | That unit divides exactly into milliseconds, 24/25/30/60 and 30000/1001 fps, and 44.1/48 kHz samples, so there is no rounding drift. |
| D5 | JSON Schema draft-07, limited to the keywords our schemas use. The engine has its own small validator, which refuses a schema with any other keyword. | Python and .NET support it too. General C++ validators report only that a subschema failed when an object or clip picks its schema by `type`; ours names the field, the allowed values and the closest match. |
| D6 | The engine API is JSON-RPC 2.0 over stdin/stdout (`animator serve`). | No port, no login and no stray server: it ends with the process that started it. |
| D7 | Validation has two passes: JSON Schema, then a semantic pass against the engine's registries. | Schemas cannot check that an ID exists or that two clips collide. |
| D8 | A "scene preset" is an environment plus a camera framing. `studio_wide`, `studio_medium`, `character_closeup` and `monitor_closeup` share one environment. | The blueprint's list mixes rooms and shots. Characters keep their state across cuts this way. |
| D9 | Secondary motion is a closed-form function of recent driver motion, not a simulation. | A simulation needs every earlier frame, which breaks arbitrary frame evaluation. |
| D10 | Tentacles are drawn as tapered vector shapes along a spline. Artwork texture is optional. | Eight bending limbs from generated sprites would show seams. |
| D11 | The pipeline has 16 stages: the dashboard's list of 15, with quality assurance run on both the preview and the final file. | Sections 11 and 12.3 of the blueprint place QA differently. |
| D12 | Placeholder art ships with the engine: every rig part and prop has a plain shape. | Phases 1 to 5 do not wait for generated artwork, and swapping art never changes a project. |
| D13 | Final output is encoded per chunk and joined without re-encoding. | One bad chunk costs one chunk. In a test with FFmpeg 6.1.1, the joined file decoded to exactly the same frames as its parts. |

### 2.1 Pinned versions

Checked on 24 December 2026. CMake downloads every C++ library itself (FetchContent), pinned by commit and SHA-256 in `cmake/dependencies.cmake`, so nothing has to be installed first.

| Component | Version |
|---|---|
| Compiler | MSVC from Visual Studio 2022 or newer, C++20, x64. GCC 13+ for Linux CI |
| Build | CMake 3.28+, Ninja, `CMakePresets.json` |
| Blend2D | commit `58ca9460b4138af6e793184682e9324e0a8053b2`. Its `BLArray::assign_data` overruns memory unless `reserve` is called first. |
| AsmJit | commit `c5e044a02494a0f01c2399940b7cd50e59880d67` |
| SDL3 | 3.4.22 |
| nlohmann-json | 3.12.0 |
| miniaudio | 0.11.26, with its stb_vorbis (decoding only) |
| tree-sitter | 0.27.3, with pinned grammars for C++, C, Python, JSON, Bash and SQL |
| CLI11, xxHash, Catch2 | 2.7.2, 0.8.4, 3.16.1 |
| FFmpeg | 8.1.1, a Windows x64 build with all four encoders, pinned by SHA-256 in `tools/ffmpeg.lock.json` and fetched by `tools/get_ffmpeg.py`. It runs as a separate program and is never linked. Linux has a build of its own there, 8.1.3. |
| llama.cpp | b13700, its Windows builds for CUDA 12.4 and Vulkan, pinned by SHA-256 in `tools/llama.lock.json`. A separate program that runs the language model. |
| Python | 3.12, with FastAPI, Pydantic 2, `mcp` 2.x and `jsonschema` |
| .NET | 10 (long-term support until 14 November 2028) |
| Fonts | Inter, JetBrains Mono, STIX Two Math, all under the SIL Open Font License, bundled in `assets/fonts` |

## 3. Determinism

The compiled project is a pure function: `frame = render(compiled_project, frame_index)`. No earlier frame is ever needed.

| Level | Promise | Test |
|---|---|---|
| 1 | Same engine build and same backend (for the GPU: same card and driver), any thread count, any order: identical pixels | Frame hashes equal, forward, reversed and random |
| 2 | Same engine build on another x64 machine, drawn by the CPU: identical pixels | Golden hashes in CI |
| 3 | Different compiler, OS, graphics card, or GPU against CPU: visually the same | PSNR of at least 45 dB per golden frame |

The hash is over raw pixels, not the MP4, because encoder output depends on FFmpeg's version.

Rules for engine code:

1. Rendering code must not read the clock, the environment, the locale or uninitialised memory, and must not iterate an unordered container.
2. Compile with `/fp:precise` (`-ffp-contract=off` on GCC). Never use fast-math.
3. Call `sin`, `cos`, `exp` and `pow` only through `core/math`, which has its own implementations, since library versions differ.
4. Parse and print numbers with `std::from_chars` and `std::to_chars`.
5. **Randomness has no state.** `noise(seed, object_id, stream, index)` hashes its inputs with xxHash64 and maps the result to [0, 1). Smooth noise interpolates neighbouring indices with smooth step. The seed is the effect's own `seed`, or the project's.
6. Frame *n* is sampled at exactly `n × den / num` seconds. A project has `ceil(duration × fps)` frames.
7. A frame belongs to the chunk or shot whose half-open interval `[start, end)` contains its time.

## 4. Coordinates and drawing order

- World units equal pixels of the canvas. The origin is top left, x goes right, y goes down.
- Angles are in degrees, clockwise. Scale 1 is the intended size.
- `position` places an object's pivot. For a character the pivot is between the feet (Balthazar) or at the body centre (octopus). For a rect, ellipse, text or component it is the centre. For a line, polyline or path it is the origin of its own points, so that animating the points does not move the rest of the shape.
- Child transforms are relative to the parent's pivot: `world = parent × translate(position) × rotate × scale × translate(-pivot)`.
- An object with a parent uses `position`, never `mark`.
- Slot `main_monitor#screen` has its own space, 1600 × 900 with the origin at its top left, clipped to the screen. Its content scales with the monitor.
- Environments have artwork 5% beyond the canvas on every side: x from -96 to 2016, y from -54 to 1134.

**Order.** Sort by layer order, then `z`, then ID. A parent and its children draw as one unit at the parent's place, children sorted by `z` then ID (negative `z` goes behind the parent). Array order never matters.

| Layer | Order | Holds |
|---|---|---|
| `background` | 0 | Wall, floor |
| `wall` | 100 | Panels, shelves |
| `screens` | 200 | Monitors and their content |
| `characters_back` | 300 | Characters behind the desk, concept diagrams |
| `desk` | 400 | Desk and props |
| `characters_front` | 500 | Characters by default |
| `foreground` | 600 | Objects near the viewer |
| `fx` | 700 | Effects |
| `overlay` | 800 | Captions and labels, in screen space, unaffected by the camera |

An object that names no layer goes on `characters_front` if it is a character, otherwise on `characters_back`.

An object with opacity below 1 is drawn to an offscreen image first, so its parts do not show through each other. Compositing is premultiplied sRGB, 8 bits per channel. Sprites drawn below half size use a prebuilt half-size chain to avoid shimmer.

## 5. Project file

Schema: `project.schema.json`. Main rules beyond the schema:

- Object IDs are unique across the project **and** its environments. `camera` is reserved. Agents refer to objects by ID only.
- An object is either in one or more `stages` or has a `parent`, never both. An object in two stages has the same state in both.
- A stage is a use of an environment. `transform.mark` names a position from it, such as `left_default`.
- `assets` pins each asset to a version, so a later library change cannot alter an old project.
- `animation_presets` are reusable groups of tweens with offsets, applied with a `preset` clip.
- Unknown fields are errors everywhere.
- All paths are relative, use forward slashes and stay inside the project folder.

- A shape with neither `fill` nor `stroke` gets the theme's `panel` as fill, or `text` as stroke if it is a line or polyline. `stroke_width` defaults to 4 for those two, otherwise 2.
- `stroke` on a text draws an edge around the letters, behind them, so half of `stroke_width` shows. Captions use it to stay readable on any picture.
- Environment artwork is used only when the project pins its asset. Otherwise the placeholder box is drawn.
- Coordinates, sizes and angles must be between -1000000 and 1000000. Parents may be nested 32 deep, JSON 64 deep, and a JSON file may be 16 MB.
- A repeated key in a JSON object is an error (`E_JSON_SYNTAX`).

Object types: `sprite`, `shape`, `text`, `group`, `character`, `component`.

### 5.1 Common properties

| Property | Type | Default | After a clip ends |
|---|---|---|---|
| `position`, `position.x`, `position.y` | vec2, number | 0, 0 | hold |
| `rotation` | angle | 0 | hold |
| `scale` | vec2 | 1, 1 | hold |
| `opacity` | number 0..1 | 1 | hold |
| `visible` | boolean | true | hold |
| `fill`, `stroke`, `color`, `tint` | color | per type | hold |
| `stroke_width`, `size`, `corner_radius` | per type | per type | hold |
| `trim_start`, `trim_end` (shapes, connectors) | number 0..1 | 0, 1 | hold |
| `text`, `reveal` (0..1 of characters shown) | string, number | -, 1 | hold |
| `frame` (sprites) | number, discrete | 0 | hold |

A clip on `position` conflicts with one on `position.x`.

### 5.2 Versions and migration

`schema_version` is `major.minor`. An engine reads its own major version and any minor up to its own. A minor version only adds optional fields. A major version ships with a migration, `migrate_N_to_N+1`, a pure JSON-to-JSON function with fixture tests. `project migrate` writes a new folder and never changes the original.

## 6. Timeline

Schema: `timeline.schema.json`.

- **Chunks** cover `[0, duration_ms)` with no gaps or overlaps. They matter for retry and caching, not for looks.
- **Shots** are also contiguous. Each names a stage and a preset, and lasts until the next shot starts.
- **Clips** change properties or run actions.
- **Audio** holds dialogue, SFX and music items.

### 6.1 Start times

Every item has exactly one of `start_ms` and `start_ref`. A reference takes the `start` or `end` of another item, or of one word in a dialogue line, plus `offset_ms`. References are resolved once, before rendering. A loop is an error. This keeps gestures on the right word when a voice line is regenerated. `timeline resolve` prints the final millisecond of every item, so timestamps are always inspectable.

### 6.2 Clip types

| Type | Meaning |
|---|---|
| `tween` | One property from `from` to `to`. Without `from`, it starts at the property's value at that time. |
| `keyframes` | Several values with an easing on each segment |
| `set` | An instant change |
| `action` | A named high-level action of a character, component or the camera |
| `preset` | A project-defined group of tweens |
| `effect` | A visual effect, from the table below |

Effects are drawn above the `fx` layer and below `overlay`. All parameters are optional, and sizes are in world units.

| Effect | Target | Parameters and defaults |
|---|---|---|
| `particles_pop` | needed | `count` 24, `spread` 260, `size` 16, `color` `#5CC8FF` |
| `glow_pulse` | needed | `radius` 260, `strength` 0.6, `pulses` 1, `color` `#5CC8FF` |
| `spotlight` | needed | `radius` 260, `strength` 0.6: how dark it gets around the target |
| `vignette` | none | `strength` 0.6 |
| `grey_world` | optional: it keeps its colours | `keep` [], colours whose hue stays, `tolerance` 10 degrees of hue, `strength` 1 |
| `speed_lines` | optional: they point at it, or at the middle of the picture | `count` 60, `radius` 420: how much stays free, `size` 18, `strength` 0.6, `color` `#FFFFFF` |
| `magnifier` | needed | `zoom` 2, `radius` 260, `color` `#5CC8FF` of the rim, `position` on the picture; without it, the glass lies over its target. `radius` is in units of the picture, not of the world. |

They follow the target as it moves. `spotlight`, `vignette`, `grey_world` and `speed_lines` fade in and out over a quarter of the clip, at most 400 ms, and a magnifier grows and shrinks. To have an effect in full from the first frame of a shot, start it that much earlier. `grey_world` changes neither the `overlay` layer nor other effects. An effect whose target is not on the current shot's stage is not drawn.

### 6.3 Value of a property at time t

1. **Compile.** Actions and presets expand to primitive clips named `<clip id>/<part>`. The result is sorted, immutable and shared by all workers.
2. Find the latest clip on that property that starts at or before *t*, by binary search.
3. If it is still running, `p = (t - start) / duration` and `value = mix(from, to, ease(p))`.
4. If it has ended, the value is `to` for `hold` properties. `release` properties, such as limb angles, blend back over 150 ms.
5. With no clip, use the object's own value, then the default.

Two clips on the same property must not overlap (`E_CLIP_OVERLAP`), which includes the parts of presets. Touching is fine: at the shared instant the later clip wins. "Later" is the one that starts later, then the one that ends later, then the one further down the file.

Details that follow from this:

- A clip on `position` drives `position.x` and `position.y`, which are what the engine stores.
- Before its first clip a property has the object's own value, even if that clip has a `from`. To hide something until it is drawn on, add a `set` at 0.
- A tween without `from` on a colour the object does not have, such as `fill` on an outline, fades in from transparent.
- Parts of a preset are named `<clip id>/0`, `<clip id>/1` and so on. `time_scale` multiplies their offsets and durations, rounded down to whole milliseconds.
- A clip the engine cannot draw yet is still checked, and `scene preview` lists it under `clips_not_drawn`.

### 6.4 Easing and interpolation

Easing maps progress: `linear` p; `ease_in` p³; `ease_out` 1-(1-p)³; `ease_in_out` 4p³ below one half, else 1-(2-2p)³/2; `smooth_step` 3p²-2p³; `step` 0 until p = 1; `cubic_bezier` [x1, y1, x2, y2] as in CSS, solved with 8 Newton steps then 20 bisection steps if needed.

Interpolation mixes values: `linear` for numbers, vectors and points; `oklab` for colors; `shortest_angle` for angles on request (plain angles are linear, so a 720° spin works); `discrete` for enums, strings, booleans and `frame`, switching at the start of the clip or, in `keyframes`, at each key. A tween on `frame` with `linear` plays the frames in between. `auto` picks these defaults. Point lists must have as many points as the object. Colors mix weighted by their alpha. The `y` handles of a `cubic_bezier` may be from -10 to 10, so a curve can overshoot, but the result stays inside the property's allowed range.

### 6.5 Events

An action emits events at known times, such as `footstep`, `landed` or `line_revealed`. Any clip can emit one through `on_complete`. All event times are known at compile time. Their use is sound: `audio_mix.event_sounds` maps an event name to an asset. They never run code. To start one clip after another, use `start_ref` with `edge: "end"`.

## 7. Characters

Schema: `rig.schema.json`. A rig is a tree of parts plus channels, expressions and anchors. Every rig has the anchors `head`, `face`, `center`, `feet` and `hand_left`/`hand_right` or `tentacle_tip_1..8`. An object or effect attached to an anchor follows it as the character moves.

The characters are drawn from the shapes in their rigs, with no image files. By default Balthazar is tired: eye bags, stubble, an old cardigan, a pencil behind his ear and a mug that says 404. The octopus, Lord Octavius, has a top hat, a monocle, a moustache and a bow tie. Artwork named by a part's `asset` is **not drawn yet**, because none exists.

A rig's `ink` gives the comic look:

- Every part and tentacle gets an outline. A part's own `outline` replaces the width, and 0 leaves it out.
- `shade` on a part hatches the side it points to. The lines are computed from the shape, never clipped, and are fixed to the part.
- `continues` joins a limb to the capsule before it, with no line across the elbow or knee.
- `on_face` moves a part sideways with the eyes and the mouth as the head turns.
- `hands` holds four drawings of a hand: relaxed, open, fist and point (written by `tools/make_hands.py`). With them, each arm is drawn as one smooth limb in the colours and widths of its parts: the elbow is a curve, a sleeve in the colour of the body grows out of it with no line around the shoulder, and it ends in a cuff over the hand. `sleeve` on a part of an upper arm draws a short sleeve the same way. The action picks the hand (`gesture` takes it as `hand`), a held thing closes it, and the engine mirrors it so that the thumb is on top. The left arm is behind the body unless its forearm folds over it.
- `while_free` names a channel. The part is there only while no action other than walking uses that channel, so the mug is gone while its hand points.

Nothing may cover the mouth in any of its shapes, the moustache included.

**Looks.** The rig is the bare character, and what it wears comes from its wardrobe (`wardrobe.schema.json`). A wardrobe has slots with items, and an item adds parts to the rig, changes some (a JSON merge patch for each part) or changes the face. A character object's `look` names one item per slot; for the octopus, `arms` also names one per tentacle. A look is complete: a slot it does not mention is empty, so `{}` is the bare character. Without `look` the wardrobe's `default` is worn. The clothes are put on when the project is loaded, so everything after that, from actions to hatching, treats them as parts of the rig. A part with `tentacle: N` sits at the tip of that tentacle and turns with it, and the tip is drawn once more over it as a grip. An item or slot that does not exist is an error that lists those that do.

`settings/cast.json` (`cast.schema.json`) holds the look and voice the user chose in the dashboard. `project create` copies the looks into the new project, so a later change never alters a video that exists. Git ignores the file, and an update must keep it.

### 7.1 Channels and layers

Actions claim channels. Two actions on one character may overlap only if their channels differ (`E_CHANNEL_CONFLICT`), so Balthazar can walk, talk and look at something at once.

| Character | Channels |
|---|---|
| Balthazar | `root`, `body`, `legs`, `arm_left`, `arm_right`, `head`, `face`, `eyes`, `mouth` |
| Octopus | `root`, `body`, `face`, `eyes`, `mouth`, `mood`, `tentacle_1` .. `tentacle_8` |

A pose is built in this order: idle (only on unclaimed channels), actions, direct clips on part properties, then secondary motion added on top.

- An arm on a long way (more than 30° at the shoulder) folds its elbow while it moves, so that it does not swing like a windmill. A raised arm has its elbow on the outside. The hand trails behind the arm.
- An action blends in from its start and blends out *after* its end. Both take 150 ms, or 300 ms for the gestures of an arm or tentacle, 200 ms for `look_at`, `shrug` and `react`, 250 ms for `float_to`, 350 ms for `sit` and `lean`, and 80 ms for `talk`.
- Some actions use limbs only if nothing else claims them at the time: the arms in `walk`, `run`, `walk_to`, `run_to`, `shrug` and `react`, and the tentacles in `explain` and the octopus's `react`. They never cause a conflict over those limbs, so Balthazar can point while walking.
- A clip on `eyes.*`, `mouth.*`, `mood.color` or `tentacle_N.*` holds its value and wins over actions from then on.
- `express`, `set_mood` and travel become ordinary clips with names such as `<clip id>/position`, so section 6.3 applies to them.

### 7.2 Actions in v1

Parameters in brackets are optional. "Arms" means the arm channels not otherwise claimed.

| Action | Who | Parameters | Channels | Events |
|---|---|---|---|---|
| `walk_to`, `run_to` | B | `mark` or `position` | root, body, legs, arms | `footstep` |
| `float_to` | O | `mark` or `position` | root, body | - |
| `walk`, `run` | B | [`speed`] (in place) | body, legs, arms | `footstep` |
| `float` | O | [`amplitude`, `period_ms`] | root, body | - |
| `idle` | both | - | unclaimed | - |
| `talk` | both | `line` | mouth | - |
| `express` | both | `expression`, [`intensity`] | face | - |
| `set_mood` | O | `mood` | mood | - |
| `look_at` | both | `at` (object, anchor, point or `camera`) | eyes, head (B) | - |
| `point` | both | `at`, [`arm` or `tentacle`] | one arm or tentacle | - |
| `wave` | both | [`arm` or `tentacle`] | one arm or tentacle | - |
| `explain` | O | `line`, [`energy`] | body, tentacles 1, 2, 7, 8 | - |
| `gesture` | B | [`arm`, `energy`, `hand`] | one or both arms | - |
| `shrug` | B | - | body, arms, head | - |
| `think` | both | - | one arm or tentacle, head or body | - |
| `jump` | both | [`height`] | root, body, legs (B) | `landed` |
| `react` | both | `kind`: `surprised`, `annoyed`, `delighted`, `confused` | body, head (B), arms or tentacles 3 to 6 | - |
| `check_watch` | B | - | arm_left, head, eyes | - |
| `sit`, `lean` | B | [`mark` or `position`] | root, body, legs | - |

- `run_to` derives the step count from distance and stride (B: walk 130 units, run 230 units per step) and fits it to the duration, so feet do not slide. Speeds outside 150 to 1400 units per second give `W_UNNATURAL_SPEED`.
- `walk_to`, `run_to` and `float_to` write to `position` and follow its overlap rule. Direction of travel sets `facing`, which is also an ordinary property (`left` or `right`). A mark must exist on every stage the character is on; the first of them gives the position.
- `sit` and `lean` first travel to the mark, if there is one, in at most half of the clip and at most 900 ms. A stool appears while Balthazar sits.
- Looking or pointing at another character aims at where its anchor is at rest, so two characters that look at each other do not depend on each other. Its position and travel are followed.
- Pointing uses two-bone inverse kinematics solved directly, so it needs no iteration.

### 7.3 Faces and speech

Expressions, defined in each rig. Balthazar: `neutral`, `confused`, `worried`, `excited`, `angry`, `surprised`, `exhausted`, `smug`, `panicked`. Octopus: `neutral`, `happy`, `excited`, `smug`, `annoyed`, `confused`, `focused`, `shocked`, `satisfied`.

Separate animatable properties: `face.expression`, `face.intensity` (0..1), `eyes.shape`, `eyes.direction` (vec2, -1..1), `eyes.open` (0..1.5), `mouth.shape`, `mouth.open`. An expression sets defaults for these, and changing it cross-fades over the clip's duration (default 250 ms).

- **Blinking** is automatic. Time is cut into 4-second slots, each with one 140 ms blink at a position chosen by `noise`. About one slot in six gets a second blink. With `blink_apart` in the rig the right eye follows the left one by that many milliseconds, as Balthazar's does.
- **The monocle** falls from the octopus's eye while `eyes.open` is above 1.2, as when he is `shocked`, and hangs on its chain.
- **Eye shapes**: `round`, `wide`, `narrow`, `half`, `happy`, `angry`, `sad`, `doubtful`.
- **Mouth shapes** for speech: `closed`, `small`, `open`, `wide`, `round`, `teeth_lip`, `tongue`, `rest`. Expressions also use `smile`, `grin`, `frown`, `smirk`, `gasp`, `grimace` and `wavy`. `talk` uses phoneme times if the alignment has them. Otherwise it splits each word into letter groups and spreads them over the word. Openness follows the loudness of the audio, measured in 20 ms windows and stored at compile time. The mouth is at `rest` in pauses over 120 ms. For a silent file, such as stand-in audio, openness is fixed for each shape.

### 7.4 Octopus colour

`mood` is `red`, `yellow`, `purple` or `green`. `mood.color` is the animatable colour behind it, and `set_mood` is a tween on it, so the usual overlap rule applies. Parts marked `recolor` are painted from a greyscale base: dark, middle and light tones map to the mood's shade, base and light colours. Mood never changes the expression, and the expression never changes the mood.

| Mood | Shade | Base | Light | Meaning |
|---|---|---|---|---|
| red | `#8E2A2A` | `#D0453F` | `#F08A7C` | Frustration, warning |
| yellow | `#A8761A` | `#EDB93A` | `#FBE08A` | Excitement, curiosity |
| purple | `#55308A` | `#8A4FD0` | `#BD93EE` | Confidence, explaining |
| green | `#2B6E55` | `#4FB286` | `#97DDBC` | Calm, approval |

### 7.5 Tentacles

Each of the eight has a root on the body and six control points, exposed as `tentacle_N.root` and `tentacle_N.points`. A centripetal Catmull-Rom curve goes through the points, is sampled 24 times and is widened into a tapered outline with a round tip.

Resting motion for control point k (0 to 5): `rest_k + normal × A × (k/5)^1.5 × sin(2π(t/T + phase) - 0.9k)`, with A = 14 units, T = 2.6 s ± 15% chosen by `noise`, and a different phase per tentacle.

**Follow-through.** Point k lags the body: `offset_k(t) = Σ w_k(i) × (d(t - i·25 ms) - d(t))` for i = 0..23, where d is the root's world position before secondary motion and w_k are normalised samples of a damped spring response (2.2 Hz, damping 0.45, delay 30 ms × k). Before time 0, d is d(0). The cost is fixed and any frame can be evaluated alone. Balthazar's hair and sleeves use the same function. The lag is limited smoothly to 130 units, so a very fast move does not tear a limb away.

## 8. Camera and shots

Camera state is `center`, `zoom` (1 shows the full canvas) and `rotation`.

| Preset | Environment | Centre | Zoom |
|---|---|---|---|
| `studio_wide` | `technical_studio` | 960, 540 | 1 |
| `studio_medium` | `technical_studio` | 960, 575 | 1.12 |
| `character_closeup` | `technical_studio`, `concept_stage` | subject's `head` | 2 |
| `monitor_closeup` | `technical_studio` | 960, 390 | 1.9 |
| `concept_stage` | `concept_stage` | 960, 540 | 1 |
| `floating_object_demo` | `floating_object_demo` | 960, 540 | 1 |

- Each shot starts from its preset. Camera clips target `camera`, change it within the shot and must not cross into the next (`E_CAMERA_CROSSES_SHOT`).
- Camera actions: `pan_to` (`at`), `zoom_to` (`zoom`), `focus` (`at`, [`margin`], fits an object or part), `follow` (`target`, [`smoothing_ms`]), `shake` ([`amplitude`, `frequency`]), `wobble` ([`amplitude`, `frequency`, `tilt`]), `dramatic_zoom` ([`zoom`]), `reset`. `shake` dies away; `wobble` stays the same for its whole clip and is meant to run under a shot, beside other camera actions. `follow` averages the target's position over a trailing window, so it stays a pure function of time.
- **Bounds.** After all camera motion, the visible rectangle, including rotation, must lie inside the environment's bounds. If it is too large, zoom rises just enough; then the centre is moved inside. Shake is applied before this step and uses the 5% margin.
- `dramatic_zoom` multiplies the zoom there is, by 1.5 unless told otherwise. `focus` works on characters, components and their parts, such as `memory_diagram#block_a`.
- Transitions: `cut`, `dissolve`, `fade_black`, `wipe_left`, `wipe_right`, `zoom_through`. During one, both shots are drawn. The outgoing shot keeps animating past its end. A transition runs in the first moments of the new shot, so that a cut placed on a word or a beat stays there. It must be over before that shot ends (`E_SHOT_COVERAGE`). On the first shot it comes from the background colour.

**Vertical videos.** The canvas is 1920 × 1080, or 1080 × 1920 for a vertical video; nothing else. Each environment has a layout for both, with the same ID and the same names of marks, monitors, layers and presets, and the engine takes the one that fits the canvas. Positions given as numbers, and the sizes of components, are the project's own business. In the vertical studio the main monitor is above the characters, the same size as in the wide one, and the side monitors are above it. Preview sizes are turned as well.

For the vertical layouts, centre and zoom are: `studio_wide`, `concept_stage` and `floating_object_demo` 540, 960 at 1; `studio_medium` 540, 1010 at 1.12; `character_closeup` the subject's `head` at 1.7; `monitor_closeup` 540, 630 at 1.12.

## 9. Technical visuals

A component is a parameterised object that draws itself, exposes parts and has its own actions. Parts are addressed as `object#part`, for example `memory_diagram#block_a`, and can be the target of arrows, pointing and camera focus.

Each component is one C++ class registered with: ID, property schema, parts, anchors, animatable properties, actions, events, one example and a validation function. Registration without a description and a working example must fail the build's test step. The classes are in `engine/src/visuals`.

A component is made once, from its properties and all of its actions in order of time. It plays through them, so it knows what exists at every moment and refuses what makes no sense then (`E_COMPONENT_STATE`). After that, drawing any moment is a pure function of time.

### 9.1 Layout rules

- Layout is computed from properties and is itself animated: when a block is added, others glide to their new places over the action's duration.
- Theme colours and text styles come from `templates/theme.json`. A project's `colors` replaces any of its colours by name, so one video can be a jungle and the next an ice cave. The names are `background`, `pattern` and `pattern_2` (the stage and what moves on it), `panel`, `line`, `text`, `muted`, `accent`, `warn`, `ok`, `danger`, and for the room `wall`, `wall_shade`, `floor`, `floor_shade`, `wood`, `ink`.
- Environments are painted with them: an object of a scene template can take its colour from the theme (`paint`) and carry shapes of its own (`art`), whose colours are names from the theme or hexadecimal.
- `backdrop.pattern` on the layer `background` is scenery. The layout warnings below do not look at that layer.
- Text must be at least 24 pixels high on the final frame while it is meant to be read, otherwise `W_TEXT_TOO_SMALL`. On the main monitor in `studio_wide`, that means a size of 40 or more in screen units.
- Text and diagrams must stay within a safe area 5% inside the frame (`W_OUTSIDE_SAFE_AREA`).
- Both warnings come from looking at the finished picture every 200 ms, outside transitions. Content of monitors is exempt from the safe area, and the small side monitors from both. While a camera move goes closer to something, what it leaves behind may be cut off.
- Text widths are computed from the font files (`core/font_metrics`), so a layout does not depend on who draws it.

### 9.2 Catalogue

"Phase" is when a component is due. Phase 4+ components can be added without changing any schema.

| Component | Key properties | Actions | Phase |
|---|---|---|---|
| `code.window` | `language`, `source`, `title`, `width`, `font_size`, `line_numbers` | `reveal_lines`, `type_lines`, `highlight_lines`, `clear_highlight`, `scroll_to`, `replace_lines` | 4 |
| `code.terminal` | `prompt`, `lines`, `width` | `type_command`, `print_output`, `clear` | 4 |
| `diagram.box` | `label`, `width`, `height`, `style` | `appear`, `disappear`, `highlight`, `pulse` | 4 |
| `diagram.connector` | `from`, `to`, `label`, `route` (`straight`, `curved`, `elbow`), `arrow` | `draw`, `retract`, `flow`, `highlight` | 4 |
| `diagram.flowchart` | `nodes`, `edges`, `direction` | `reveal_node`, `reveal_all`, `walk_path` | 4 |
| `diagram.table` | `columns`, `rows` | `reveal_row`, `highlight_cell`, `set_cell` | 4 |
| `diagram.graph` | `nodes`, `edges`, `layout` (`layered`, `circle`, `manual`) | `reveal`, `visit`, `highlight_path` | 4 |
| `diagram.chart` | `kind` (`line`, `bar`, `race`, `pie`, `icons`), `series`, `axes`, `winner` (`biggest`, `smallest`, `none`) | `draw`, `highlight_point` | 4 |
| `diagram.steps` | `items` | `reveal_step`, `complete_step` | 4 |
| `diagram.math` | `latex` (listed subset) | `reveal`, `highlight_term` | 4 |
| `memory.stack_heap` | `stack_frames`, `width`, `height`, `show_addresses` | `push_frame`, `pop_frame`, `add_variable`, `set_value`, `allocate`, `free`, `connect_pointer`, `disconnect_pointer`, `dereference`, `highlight`, `move_object`, `mark_leaked` | 4 |
| `memory.blocks` | `cells`, `start_address`, `cell_bytes` | `fill`, `clear`, `highlight_range` | 4 |
| `data.array` | `values`, `labels` | `compare`, `swap`, `set_value`, `highlight`, `insert`, `remove` | 4 |
| `ui.clock` | `time`, `style` (`hands`, `digital`), `label`, `size` | `run_to`, `highlight` | 4 |
| `ui.meter` | `label`, `value`, `maximum`, `unit`, `warn_at`, `danger_at` | `set_value`, `pulse` | 4 |
| `backdrop.pattern` | `pattern` (`waves`, `lines`, `rays`, `dots`, `grid`, `code`), `speed`, `bright`, `colors`, `width`, `height` | `flash` | 8 |
| `cpp.class_diagram`, `cpp.call_stack`, `cpp.compile_pipeline`, `cpp.template_expansion` | per component | per component | 4+ |
| `net.topology` | `nodes` (`client`, `server`, `router`), `links`, `boundaries` | `send_packet`, `request`, `respond`, `drop_packet` | 4+ |
| `ai.neural_network`, `ai.tokens`, `ai.attention`, `ai.embeddings`, `ai.pipeline` | per component | per component | 4+ |
| `system.architecture` | `nodes` (`database`, `load_balancer`, `queue`, `cache`, `service`), `links` | `route_request`, `replicate`, `shard`, `enqueue`, `dequeue`, `fail_node`, `recover_node` | 4+ |

Math supports numbers, letters, operators, Greek letters, `\frac`, `\sqrt`, `\sum`, `\int`, `\log`, superscripts, subscripts, parentheses and `\text`, and also `\prod`, `\left`, `\right`, `\quad`, function names such as `\sin` and `\max`, and common symbols such as `\leq`, `\infty` and `\partial`. Anything else is `E_MATH_UNSUPPORTED`.

`ui.clock` and `ui.meter` belong on the layer `overlay`, where the camera does not move them.

Rules that all of them share:

- Lines of code, rows, steps and chart points are numbered from 1. Array items and memory cells are numbered from 0, as in code.
- Something that a reveal or type action names is hidden until then. Everything else is there from the start.
- `highlight_lines` lasts until `clear_highlight` or the next `highlight_lines`. Other highlights last as long as their clip.
- `allow_invalid` belongs to `dereference`, `free` and `set_value`. A freed block stays visible in grey.
- `diagram.connector` follows the objects and parts it connects. Nothing can be attached to a connector.
- Syntax colours come from a small lexer of our own for `cpp`, `c`, `python`, `json`, `bash` and `sql`. Colouring needs no full parser, and this avoids one more dependency per language.
- Formulas use the bundled font STIX Two Math (SIL Open Font License).
- The 4+ components are accepted and drawn as labelled boxes. `project validate` lists them under `not_checked`.

### 9.3 Worked example

A pointer to a heap block takes four clips. The component draws the frame, variable, address, block and arrow.

```json
{ "id": "m_variable", "type": "action", "target": "memory_diagram", "action": "add_variable",
  "start_ms": 5000, "duration_ms": 500, "params": { "frame": "main", "id": "p", "type": "int*", "label": "p" } }
{ "id": "m_alloc", "type": "action", "target": "memory_diagram", "action": "allocate",
  "start_ref": { "ref": "line_02", "edge": "start", "word": 6 }, "duration_ms": 700,
  "params": { "id": "block_a", "label": "int", "value": "42", "address": "0x5A10" } }
{ "id": "m_connect", "type": "action", "target": "memory_diagram", "action": "connect_pointer",
  "start_ref": { "ref": "m_alloc", "edge": "end" }, "duration_ms": 700, "params": { "from": "p", "to": "block_a" } }
{ "id": "m_deref", "type": "action", "target": "memory_diagram", "action": "dereference",
  "start_ref": { "ref": "line_03", "edge": "start", "word": 2 }, "duration_ms": 1500, "params": { "pointer": "p" } }
```

The component checks meaning as well as shape. Dereferencing a freed block is `E_COMPONENT_STATE` unless the clip sets `"allow_invalid": true`, which draws it as an error. That lets a video teach the mistake on purpose.

## 10. Engine interfaces

### 10.1 One registry

Every operation is registered once in C++ with its name, parameter schema, result schema, access class, description and example. The CLI, the JSON-RPC API, the manifest, the MCP tool list and the reference documentation are all produced from that registry, in `engine/src/registry`. Parameters are checked against the schema in one place, whoever calls.

| Operation | CLI | MCP tool | Access |
|---|---|---|---|
| `engine.info` | `animator info` | `get_engine_info` | read |
| `engine.capabilities` | `animator capabilities [--section S] [--id I]` | `get_capabilities` | read |
| `schema.export` | `animator schema export <kind>` | `get_schema` | read |
| `scene.list` | `animator scene list` | `list_scenes` | read |
| `character.actions` | `animator character actions <id>` | `get_character_actions` | read |
| `assets.list`, `assets.inspect` | `animator assets list`, `... inspect <id>` | `list_assets`, `inspect_asset` | read |
| `project.create` | `animator project create <dir> [--template T]` | `create_project` | write_project |
| `project.inspect` | `animator project inspect <dir>` | `inspect_project` | read |
| `project.validate` | `animator project validate <dir>` | `validate_project` | read |
| `project.migrate` | `animator project migrate <dir> <new_dir>` | - | write_project |
| `project.package` | `animator project package <dir>` | - | write_project |
| `timeline.validate` | `animator timeline validate <file>` | - | read |
| `timeline.resolve` | `animator timeline resolve <dir>` | `resolve_timeline` | read |
| `scene.preview` | `animator scene preview <dir> --at <ms>` (one PNG) | `preview_frame` | render |
| `engine.gpu_check` | `animator gpu-check <dir>` | - | render |
| `audio.mix` | `animator audio mix <dir>` | `mix_audio` | render |
| `render.preview` | `animator render preview <dir> [--chunk C]` | `render_preview` | render |
| `render.final` | `animator render final <dir>` | `render_final` | render |
| `render.regenerate_chunk` | `animator render chunk <dir> <chunk>` | `regenerate_chunk` | render |
| `render.inspect` | `animator render inspect <dir> [--render R]` | `inspect_render` | read |
| `render.cancel` | `animator render cancel <dir> [--render R]` | `cancel_render` | render |

The tools for whole video jobs (`submit_job`, `list_jobs`, `get_job_status`, `get_logs`, `pause_job`, `resume_job`, `cancel_job`, `retry_job`, `regenerate_job_chunk`, `reject_job`) come from the orchestrator (section 13). None of them approves: an approval is there so that a person looks.

- `engine.capabilities` without a section is about 160 KB, so callers ask for one section, or one item of it.
- `project.create` copies a folder of `templates/projects`, sets its IDs and never replaces anything. Inside the engine's own folder, new projects may only be in `jobs/`.
- `project.package` writes a ZIP with the project's files, without `.animator/` and `previews/`. The same files give the same ZIP.
- `project.inspect` also works while the project has mistakes.

### 10.2 CLI behaviour

- `scene preview` also answers with `objects`: the box of each visible object and component part on the picture, in canvas pixels, for lining things up.
- `scene preview` takes `--profile` (section 12) and `--out`, a PNG path inside the project; the default is `previews/frame_<ms>.png`. `--window` opens the preview window instead: arrow keys step in time, R reloads, Esc closes.
- `--renderer` is `auto` (the GPU if there is a real one, otherwise the CPU with the warning `W_NO_GPU`), `gpu` (fail with `E_GPU` if there is none) or `cpu`. Results name the backend and the graphics card under `renderer`.
- `--ffmpeg` names the FFmpeg program. It is an option of the program and never a parameter of an operation, so no API caller can choose what gets run.
- `--home` names the folder with `templates/` and `assets/`. By default it is found by walking up from the program. Without `--workspace`, each project folder is its own workspace.
- Standard output is exactly one JSON document matching `result.schema.json`. `--human` prints readable text instead.
- Standard error is one JSON log object per line, including progress.
- Exit codes: 0 success, 1 internal error, 2 bad usage, 3 validation failed, 4 not found, 5 render failed, 6 file error, 7 FFmpeg or other tool failed, 8 not permitted, 9 cancelled.

### 10.3 API behaviour

`animator serve` reads JSON-RPC 2.0 messages from standard input, one per line. The method is the operation name and the result is the same envelope as the CLI. A failed operation is a normal result with `ok: false`; JSON-RPC errors are only for malformed calls. Render calls return a `render_id` and `"started": true` at once and send `render.progress` notifications at most four times a second. At the end comes the notification `render.finished`, whose parameters are the whole result envelope. A render that cannot start, for example because the project has mistakes, answers with that result directly. One process serves one client and runs one render at a time; a second is refused with `E_BUSY`. Other calls are answered meanwhile. Batches work. When the input ends, a running render is cancelled and the process ends. Render state is on disk (`render_status.schema.json`), so another process can inspect it.

### 10.4 Diagnostics

Each error or warning has `code`, `severity` and `message`, plus whichever apply of `file`, `pointer`, `line`, `column`, `object_id`, `chunk_id`, `clip_id`, `time_ms`, `allowed_values` and `suggestion`. Validation reports every problem it finds, up to 100, rather than stopping at the first. Unknown names suggest the closest known one by edit distance.

```json
{ "code": "E_REF_UNKNOWN", "severity": "error", "message": "No object is called \"baltazar\".",
  "file": "timeline/timeline.json", "pointer": "/clips/0/target", "line": 63, "column": 17,
  "clip_id": "b_run_in", "suggestion": "Use \"balthazar\"." }
```

| Group | Codes |
|---|---|
| Format | `E_JSON_SYNTAX`, `E_SCHEMA`, `E_SCHEMA_VERSION` |
| Names | `E_ID_DUPLICATE`, `E_REF_UNKNOWN`, `E_PROPERTY_UNKNOWN`, `E_ACTION_UNKNOWN`, `E_COMPONENT_UNKNOWN`, `E_PARENT_CYCLE` |
| Values | `E_VALUE_TYPE`, `E_VALUE_RANGE`, `E_PARAMS`, `E_COMPONENT_STATE`, `E_MATH_UNSUPPORTED` |
| Time | `E_TIME_REF_CYCLE`, `E_CLIP_OUT_OF_RANGE`, `E_CLIP_OVERLAP`, `E_CHANNEL_CONFLICT`, `E_CHUNK_COVERAGE`, `E_SHOT_COVERAGE`, `E_CAMERA_CROSSES_SHOT`, `E_PRESET_STAGE_MISMATCH`, `E_DURATION_LIMIT` |
| Media | `E_ASSET_UNKNOWN`, `E_ASSET_MISSING`, `E_ASSET_HASH`, `E_ASSET_FORMAT`, `E_AUDIO_DURATION`, `E_DIALOGUE_OVERLAP`, `E_GLYPH_MISSING` |
| Running | `E_PATH_FORBIDDEN`, `E_NOT_PERMITTED`, `E_IO`, `E_FFMPEG`, `E_VERIFY`, `E_CANCELLED`, `E_BUSY`, `E_GPU`, `E_INTERNAL` |
| Warnings | `W_NO_GPU`, `W_NO_FILTERS`, `W_ENCODER_FALLBACK`, `W_LOUDNESS`, `W_TEXT_TOO_SMALL`, `W_OUTSIDE_SAFE_AREA`, `W_UNNATURAL_SPEED`, `W_CHARACTER_COVERS_CONTENT`, `W_AUDIO_CLIPPING`, `W_ASSET_DEPRECATED`, `W_LONG_STILL` |

`W_CHARACTER_COVERS_CONTENT` is sampled every 200 ms and comes after three samples in a row, in shots that do not zoom in on a part. `W_LONG_STILL` comes from a render that finds the same picture for more than 1.5 s. The orchestrator adds `E_STAGE`, for a stage that failed for a reason outside the engine, and `W_PRODUCTION`, for what a production report should tell a person.

### 10.5 Capability manifest

`engine.capabilities` returns a document matching `capabilities.schema.json`, built at run time from the registries. It carries a full parameter schema and an example for every operation, action, component and effect, and describes every property, easing, transition, text style and error code. Nothing in it is written by hand. A test must run every `example` it contains.

### 10.6 Permissions

Access classes are `read`, `write_project`, `render`, `assets` and `admin`. The engine takes `--workspace <dir>` and `--allow <classes>`; the default allows the first three. Every path is resolved to its real location and must be inside the workspace or the read-only asset library, which also covers links, drive letters, network paths and Windows device names such as `NUL`. No operation can run a command, load a plugin or write to engine source. Changing the engine is a separate activity in the repository, never part of making a video.

### 10.7 MCP

`orchestrator/mcp/server.py` starts `animator serve` and offers every operation that has an MCP tool name. It takes names, descriptions and schemas from the manifest. It adds only two things: `preview_frame` also returns the picture, and a render tool waits up to 25 seconds for the end before it answers with `"started": true`, after which the client calls `inspect_render`. It needs the Python package `mcp`, version 2.

## 11. Assets

Schema: `asset_manifest.schema.json`. Production art is PNG, sRGB, 8-bit with alpha. Audio is 48 kHz WAV or OGG.

- IDs are dotted: `character.balthazar.head`, `environment.technical_studio.desk`, `prop.coffee_cup`, `sfx.footstep_soft`, `music.calm_loop_01`.
- An approved version is never changed. A new image under the same ID gets `version` + 1 and a new file, `<name>.v2.png`. Old projects keep the old one.
- `scale` maps artwork pixels to world units. Draw characters and props at twice their on-screen size, so 2× close-ups stay sharp.

**Import**, done by the orchestrator (`orchestrator/assets.py`): file lands in `assets/inbox/` → decode check → type, size and alpha check → name check → duplicate check (SHA-256, then a perceptual hash) → shown beside both characters → approval → copy into the library → manifest updated by writing a temporary file and renaming it. Failures stay in the inbox with a `<file>.report.json`. Rejected files move to `assets/inbox/rejected/`. Likeness to the reference is a score for a reviewer, not an automatic rejection.

**Drawings by the model** (`orchestrator/drawings.py`). They are data for `pictures/shapes.py` and not files, so they live in the database, where an update of the engine keeps them, and not in the manifest. When a video has no drawing of something, its name is noted (`wanted`). While no job is queued, the worker has the model draw it (`agents/artist.py`), and stops at once for a new job. The model then judges the drawing (`waiting`): it gets only the shapes, and has to name the thing twice among five others. If it does, the drawing is `approved`; if not, a person decides. A person can reject any drawing, also an approved one, and then the thing is not drawn again unless a person asks. New videos find approved drawings by their name or other words, after the ready ones, and the storyboard holds a copy, so finished videos never change. `asset_library.draw_missing` and `asset_library.auto_review` (both on) turn these steps off. An agent in the model's place is not asked. The model makes no sounds.

**Art needed.** For Balthazar: head, torso, two upper arms, two forearms, four hand poses, two upper legs, two lower legs, two feet, and separate eyes, brows and mouths, each with rounded, overlapping joints. For the octopus: greyscale body, eyes, brows and mouths, plus an optional tentacle texture. Image models rarely produce clean separated parts, so plan for one careful manual or semi-automatic cutting session per character. It is a one-time cost, and D12 keeps it off the critical path.

## 12. Audio and export

Voice files are matched to their alignment by a hash of the samples, not of the file, because some storage services add metadata to media files.

**Audio.** The engine mixes offline to 48 kHz stereo in 32-bit float. Files may be WAV or OGG Vorbis at any rate; a windowed sinc filter changes it. Dialogue, SFX and music are separate buses, and each event with a sound in `event_sounds` plays it. Music drops by `duck_db` while anyone speaks, using fades computed from the dialogue times: it is down when the voice starts, and stays down in pauses shorter than `duck_attack_ms` + `duck_release_ms`, so it does not pump. The mix is measured to ITU-R BS.1770, one gain (at most 40 dB) brings it to -14 LUFS, and a limiter that looks 5 ms ahead holds true peak at -1 dBTP. The gain is corrected for what the limiter takes away. More than 9 dB of limiting is `W_AUDIO_CLIPPING`, and a loudness more than 1 LU off is `W_LOUDNESS`. The mix is also saved as `audio/mix.wav`, 24-bit. `audio.mix` can leave out sound effects (also those of events), music, or both, and brings what is left to the same loudness. A mix with nothing to hear stays silent and is reported as such.

**Frames.** Each worker thread prepares whole frames. The GPU draws up to three at a time, or Blend2D draws them in single-thread mode. A bounded queue puts them in order for FFmpeg as raw `bgr0`. Working memory is capped at about 8 MB × 3 per worker plus the cache.

**Speed goal.** At most 40 ms per frame per core on average. A 60-second video has 1800 frames, so four workers would take about 18 seconds plus encoding.

| Profile | Size | Encoding |
|---|---|---|
| `draft` | a third: 640 × 360 | CRF 30, `ultrafast` |
| `preview` | half: 960 × 540 | CRF 26, `veryfast` |
| `final` | the canvas: 1920 × 1080, 30 fps | H.264 High, CRF 16, `slow`, `yuv420p`, BT.709 tagged, closed GOPs, fixed thread count, AAC 192 kb/s, faststart |

Lower profiles render the same scene at a smaller scale. They do not change layout or timing.

**Video encoder.** The final video is encoded on the GPU where the computer can. `render.video_encoder` in the config is `auto`, `h264_nvenc` (NVIDIA), `h264_amf` (AMD), `h264_qsv` (Intel) or `libx264` (CPU). The rules are:

- `auto` takes the first in that order that works. Works means that FFmpeg encodes ten generated 1920 × 1080 frames with the real settings and FFprobe reads them back, because FFmpeg lists encoders the computer has no hardware for. The answer is kept until the FFmpeg build, the graphics card or its driver changes.
- The file has the properties in the table above whoever encodes it: H.264 High, `yuv420p`, BT.709 tagged, closed GOPs. Hardware encoders take a constant quality instead of CRF and need more bits for the same look. Their settings must reach at least the PSNR and SSIM of libx264 at CRF 16, which `tools/measure_encoders.py <project>` measures on a computer. **Not measured yet**: the settings in `export/ffmpeg.cpp` are a first guess, because no computer with a graphics card has run them.
- One video uses one encoder. Joining chunks without re-encoding (D13) only works for segments with the same stream settings. If the encoder fails part way, all segments are encoded again with `libx264`, with the warning `W_ENCODER_FALLBACK`.
- `draft` and `preview` always use `libx264`, because starting a hardware encoder takes longer than encoding them. NVIDIA's consumer cards limit how many encodes run at once, so chunks are encoded one at a time.
- The FFmpeg build in `tools/ffmpeg.lock.json` must include all four encoders.
- The production report names the encoder, the backend and the graphics card.

**Chunks and cache.** Each chunk is encoded as its own segment under `.animator/cache/segments/`. The cache key is a SHA-256 of the engine's program file, the backend (for the GPU also the card and its driver version), the FFmpeg build, the video encoder, the profile, and **the content of every frame in the chunk**: the drawing itself as data (`Renderer::content_hash`), made without drawing it. This replaces a key made from the clips and objects that can affect the chunk. It cannot miss a dependency, and an edit costs only the chunks it changes the look of. It takes about 0.2 s for a minute of video. A segment is used only if its own hash still matches its note, so a damaged file is made again. Segments unused for 14 days are deleted. `render final` reuses matching segments, joins them without re-encoding, then adds the audio. `render chunk` drops one segment and repeats that. A render that was killed continues from its finished segments when it is started again.

**Results.** `render final` writes `final/video.mp4` with `.srt` and `.vtt`. `render preview` writes `previews/preview_NNN.mp4` with a new number each time, and with `--chunk` only that chunk. The state of each render is in `.animator/renders/<render_id>/status.json`, updated at most four times a second. `render cancel` leaves a file there that the render looks for.

**Finding FFmpeg.** `--ffmpeg <path>`, then `tools/ffmpeg/bin` in the engine's folder, then the `PATH`. FFprobe must be beside it.

**Verification.** The output is written to a temporary name and renamed only after FFprobe confirms its size, frame rate, exact frame count, colour tags, both streams, and an audio length within 50 ms. A render that fails this has failed.

**Subtitles.** SRT and VTT from the alignments, unless nobody speaks, at most two lines of 42 characters. A sentence starts a new one. The words come from the line's `text`, which has the punctuation.

**Sounds and voices we ship.** The music and effects in `assets/audio` are computed by `tools/make_audio_assets.py` and `tools/make_bop_audio.py`, without samples or recordings. Voices are Kokoro stock voices (Apache 2.0), made by `tools/make_voices.py`, which reads word and sound times from the model's own plan. Nobody's voice is cloned.

### 12.1 Drawing on the GPU

The painter in `renderer.cpp` draws through the `Canvas` interface and does not know which backend is behind it. `CpuCanvas` draws at once with Blend2D. `GpuCanvas` turns the frame into plain data, on any thread, and `GpuSession` sends that to the GPU.

- **Outlines** of strokes and letters come from Blend2D on both backends, so they are the same shapes. Curves become straight lines at most 0.05 pixels from the curve.
- **Edges.** For each pixel the GPU adds up the area to the right of every edge of a path, in a 32-bit float mask, then takes `min(|sum|, 1)`. That is exact coverage with the nonzero fill rule, the same as Blend2D, and not multisampling. Masks are packed on shared pages, so a frame takes a few passes however many shapes it has.
- **Layers** (opacity below 1, turned screens) are 8-bit premultiplied textures, as in section 4. Images are filtered by our own code, because cards round the weights of their built-in filter.
- **Choice.** `auto` skips drivers that imitate a GPU on the CPU, since Blend2D is several times faster than those. The backend is chosen once per render. If the GPU fails part way, the render stops with `E_GPU`; starting again on the CPU redraws every frame.
- **Shaders** are in `gpu_shaders.hlsl`. `tools/build_shaders.py` compiles them to DXIL and SPIR-V in `gpu_shaders.h`, which is committed, so a build needs no shader compiler. CI fails if the header is out of date.
- **Checking a computer.** `animator gpu-check <dir>` draws up to 60 frames both ways and reports whether the GPU repeats itself exactly, how far it is from the CPU, and the time per frame. It fails if the frames are not repeatable or are under 45 dB.

New drawing code must go through `Canvas`, with no Blend2D images or contexts of its own, or it will be missing on the GPU.

### 12.2 Filters

`filters` in `project.json` lists styles for the whole finished picture, applied in this order: `hand_drawn` (rough ink lines, warm paint, hatching; drawn anew about seven times a second) and `dots` (large, soft, stretched blobs of colour, as in a Gaussian splat scene; the dashboard calls it Splats). Without the list nothing changes.

- Each filter is two full-screen steps after the frame is painted. The first writes what it finds around each pixel (outlines, or the direction in which the shapes run) into alpha, the second draws.
- The frame also carries a layer that marks things in red and letters in yellow (`SubjectsCanvas`); what is on the layers `background` and `wall` is scenery. So things get smaller and denser blobs than what is behind them, and letters stay sharp on a soft piece of the original picture.
- Lengths are in units of the canvas, so a small preview shows the same strokes. All chance comes from whole numbers, the place and the time, so a frame is always the same on one graphics card.
- Their fine strokes need about six times the data of a plain video, so libx264 and NVENC get a limit of 20 Mbit/s for videos with filters. Hatching and paper stay still between the beats, and only outlines and the edge of the paint move.
- The CPU does not draw filters. It draws the plain picture and warns with `W_NO_FILTERS`.
- `content_hash` leaves them out, so that `W_LONG_STILL` still finds a picture in which nothing happens. The key of a cached chunk has them, and where the chunk starts.

## 13. Orchestrator

Python package `orchestrator`, FastAPI on `127.0.0.1:8090`. One process owns the queue and is the only writer to the database.

### 13.1 Stages

| Stage | Main output | Done when |
|---|---|---|
| `topic` | `brief/brief.json` | Defaults applied |
| `research` | `brief/fact_sheet.json` | Schema valid, every concept has a source |
| `script` | `script/plan.json`, `script/script.json` | Schema valid, 100 to 160 words (more or fewer for another length), known expressions and moods |
| `script_review` | `script/script_review.json` | Verdict is `approved`, otherwise back to `script` |
| `segmentation` | `script/story_chunks.json` | Every line used once, in order; 5 to 8 chunks |
| `voice` | `audio/*.wav`, `*.alignment.json` | Total speech fits into 40 to 75 s; if not, back to `script`, never sped up |
| `visual_planning` | `storyboard/storyboard.json` | All names exist in the manifest |
| `timeline` | `timeline/`, `project.json` | `project validate` passes |
| `scene_construction` | Resolved timeline | Engine compiles it and all assets load |
| `animation` | Contact sheet, one frame per second | No engine warnings above the limit |
| `audio_mix` | `audio/mix.wav` | Loudness and peak in range |
| `preview_render` | `previews/` | Verified file |
| `preview_qa` | `reports/preview_qa.json` | Checks pass; a failure names its chunk |
| `final_render` | `final/video.mp4` | Verified file |
| `final_qa` | `reports/final_qa.json` | Checks pass |
| `packaging` | `reports/production_report.json`, `final/thumbnail.png` | All files present with hashes. The report names the exact engine, model, voices, prompts and assets |

- A stage reads files and writes files. It writes to a folder of its own. When it is done, its files move into the job, and last of all a record with the hashes of its inputs and outputs is written to `state/stages/`. A crash in between only repeats the stage.
- `input_hash` covers all inputs, the settings the stage depends on, what it was told to do better, and, where they matter, the prompt version, the model's name and the engine program. If it is unchanged, the stage is skipped on resume. If it changed, the stage runs again.
- A file changed by hand counts as an input like any other. So a person can edit `storyboard/storyboard.json` or `project.json`, and what comes after is made again.
- Attempts default to 3. The errors from a failed attempt go into the next prompt, as described below. Script and review loop at most 3 times. After the third time, a script that is wrong, incomplete or of the wrong length fails the job with the reasons; weaker jokes or repetitions become warnings.
- **Any kind of video**: a brief may choose `kind`, `form` (a description in a person's words), `true`, `cast`, `swearing`, `scheme`, `music` and a length from 20 s to 5 minutes. `orchestrator/kinds.py` has the kinds and what each does if nothing else is chosen. Without any choice a video is the roast with both characters. `agents/freeform.py` writes every other kind, scene by scene; its lines carry their `scene`. All limits of length and words come from `pace.size`.
- **Cast**: `both`, one character, or `narrator`, which is only a voice (the one of Lord Octavius) over pictures. Who is not in the video is invisible from the start and nobody reacts to them. With one voice, pictures and closer looks at the thing take turns, and a character who tells it is seen at the beginning, at the end and now and then (`Director.told_shots`).
- **A person's own pictures**: approved sprites of the asset library are found by their name and tags before any ready drawing (`pictures/own.py`). The model is told the names of those that the brief or the script speaks of.
- **A roast follows one formula**: accusation, absurd consequence, steps that get worse and explain it, the way out, a lesson (`agents/writer.py`). The model invents the story first and then writes the dialogue; where there is a counter, code calculates it from one rate and announces it. When a line is wrong, only that line is written anew, because small models copy the rest of a draft anyway.
- **The model writes only content**: the facts, the script, the review, which kind of picture each chunk gets, and the data in it with the words at which it changes. **Ordinary code does the rest**: it groups lines into chunks, plans shots, acting, reactions and effects by fixed rules (`agents/director.py`), turns the storyboard into the timeline, and then gives what is seen its sounds (`pipeline/sound.py`). Small local models are good at the first and bad at the second.
- **Pace**: the music has 125 beats a minute (`MUSIC` in `pipeline/pace.py`, which knows the beat of each piece). Lines start on half beats and cuts sit on them; a shot lasts 0.75 to 2.5 s. The rules follow the reference video.
- **Sound**: code chooses it last, when every cut and clip has its time (`pipeline/sound.py`). An effect plays when the thing lands and not when it begins to fall, sounds like what the thing is made of, and is left out while the camera shows something else. Strong moments (a shock, an explosion) have silence around them, and weaker effects that would crowd them are dropped. The music stops for the last words of the consequence, comes back from its first beat with the shocked face, stops again for the last beat before the way out, and ends on a chord. Effects that a person adds to `sfx` in the storyboard always play.
- **Clear pictures**: every picture has one thing in it. One question to the model covers all parts of the video (`illustrator.shows`): it names the thing in one to three words, how many of it, a second thing if two are compared, a short label, what happens to it (it shakes, grows, explodes, is crossed out) and at which spoken word. `pipeline/scene_planning.py` finds the drawing: `find` in `orchestrator/pictures/props.py` compares the words with the names of about 380 ready things. If there is no drawing, code looks for something else that Octavius really names, then for the topic itself, and then shows the word in huge letters. It never takes a drawing that only comes close. `pipeline/showing.py` places everything: `one` large thing, `two` to compare, or `many`, up to 12 in exact rows and more as a heap with the number that the script says. Parts of some things move by themselves (`moves` in `more_props.py`), such as the pistons of the V8.
- **The real thing comes first.** Comparisons from everyday life, such as Balthazar fishing for passwords, may follow where they help to understand; code allows Balthazar in at most two pictures (`pipeline/scenery.py` plays those). Code, memory and diagrams are only offered when the topic is about programming (`agents/subject.py`), at most two of them.
- **Who is seen when**: while Octavius explains, the picture fills the screen, and while Balthazar answers, his face does, for about 1.5 s before the picture comes back. At least half of a video shows pictures without the characters (`FULL` in `agents/director.py`); when a video is behind that, faces give way to pictures.
- **Infographics**: every video that has to be true has two, and a long one more, one in the middle and one that sums up at the end (`agents/infographics.py`). Code chooses where; the model says what is on their two to four cards (a thing to draw, a name, a number or a few words), as `steps`, a `comparison` or `facts`. A number that stands in no fact is refused. Without a usable answer, code makes them from the counter or from the steps of the story. `pipeline/infographic.py` draws them.
- **Panic**: the loudest line of Balthazar, and at most one more, shows him alone, his hands at his head, before an explosion (`outbursts` in `agents/director.py`, stage `panic`).
- **How busy a picture is** gets a score from the compiled video, without a model (`pipeline/busyness.py`): things, words, characters and what covers what, soon after each cut, after everything that happens, and at the end of the shot. Each kind of shot has its own limits (`LIMITS`), an outburst has none, and a nearly empty picture fails too. Code first makes a picture simpler by rules; if that is not enough, the model plans it anew, at most twice (`CALMER`). The log of the job has all scores. The score cannot tell whether a clear picture shows the right thing.
- `llm.own_drawings` (off) lets the model draw things that the kit does not have (`agents/artist.py`), for up to `llm.picture_minutes`. An 8B's drawings can hardly be recognised, so it is meant for larger models.
- **Clock and counter**: lines of the script may carry `gauge`. The panel is there while the time and the count are announced, and then makes room. The story has them only if something can pile up: in programs, or if the facts name a rate, and then the rate has to stand in the facts. Every other topic keeps the same formula, and its steps are four or five real facts, each about another part of the thing.
- **The question gets its answer**: the story holds the answer and two to four words that have to be heard (`must_say`). Numbers of the answer, such as eight cylinders, always belong to them. Code checks that Octavius says them, that he speaks in whole sentences and not in headings, and that every number above 12 stands in the facts; the facts in turn may only have numbers from the documents, if there are any. When one of his lines is written anew, Balthazar's answer to it is, too.
- **The opening** shows the room and a face before the first picture. What happens in that picture waits until it is on the screen (`Director.hold`).
- **What is said and what is shown** differ where a line has signs or digits: the captions show "1.3-4 GB", and the voices get "one point three to four gigabytes" (`providers/spoken.py`). The word times are given back to the words that are shown.
- **Titles** have no strong swearing, because the sites hide such videos; code takes it out. The dialogue keeps it.
- **Look**: at the start of `visual_planning` the model picks one of six colour schemes on offer and what moves behind each picture (`agents/stylist.py`). The six come from sixteen, without those of the last videos, because small models write the same colours for every topic. Code makes all theme colours from a scheme's four and changes their brightness until every text can be read on every background. Every second picture has a neighbouring background colour. The storyboard keeps the result in `look`.
- **Places**: the model also picks two of six places for the two to talk in (`pipeline/places.py`): the studio with windows, a server room, a roof over the city, a library, the inside of a computer and a diner. The middle part of a video is set in the second one. A place is an environment with the marks and the main monitor of `technical_studio`, painted on sheets one behind the other (`tools/make_places.py` writes the templates). During a shot the camera goes a little to one side, and every sheet slides with it by its depth, so near things pass far ones. The slides are ordinary tweens of `position.x`; the engine knows nothing about depth.
- **Acting**: the model may name one move per line, and the words suggest up to three more, at least 1.15 s apart, each with its accent on its word (`agents/acting.py`). The listener moves only when seen, and not when his own move comes next. The listener answers strong lines with a move, and up to seven times in a video the picture cuts to him. Moves such as `facepalm`, `slump` or `tentacles_up` are not engine actions: `pipeline/moves.py` makes them from turning joints, `scale` and simple actions. Balthazar walks when all of him is in the picture.
- **Character shots** show a character from the waist up, so that the hands are in the picture; the compiler sets the camera itself, closer than the preset for a strong word (`punch` in the storyboard). In a place, the monitor and what holds it are not drawn in these shots, because they would hide most of the place. The other character is not drawn in them either: only a hand or a tentacle of it would reach in from the side.
- **Life**: every shot wobbles a little, shocks rush in with lines, punch lines shake the picture, and every fourth close-up stands before a bright sunburst instead of the room. While a chart is drawn, its bars play rising tones and the winner lands with a hit; the times are the ones of `engine/src/visuals/chart.cpp`.
- `visual_planning` lets the engine check every picture at once, in a scratch folder. The model gets the engine's messages and mends its picture. After the last attempt the beats that are wrong are left out, and if nothing useful is left, the chunk shows its most important words instead, with a warning. Decoration that the engine rejects is left out by code, and pictures that do not fit are made smaller.
- Pausing takes effect between stages, or between frames of a render, whose finished chunks are kept. Cancelling takes effect at once.
- Only one process works on the queue (`worker.lock` beside the database). Commands and agents may open the database at the same time.

**When something goes wrong.** A job must get over what does not need a person:

| What happens | What the orchestrator does |
|---|---|
| The model or voice server does not answer, there is no memory for the model, or less than 1 GB of disk is free | It waits, asks again after 2 to 60 s, and says so in the log. That uses up no attempt. After `limits.wait_for_services_s` (30 minutes) the job fails. Pausing and cancelling work meanwhile. |
| The model says nothing at all for `llm.timeout_s` | The question fails, a server of our own is restarted, and the stage tries again. Thoughts count as a sign of life, so a model may think for as long as it likes. |
| The engine says nothing for 10 minutes | It is ended and started again. Every picture is a sign of life, so a slow render goes on. |
| An unexpected error | The stage tries again, up to its attempts, after 2 and then 10 s. |
| The orchestrator or the computer stops | At the next start the job goes on from the last finished stage. A pause or cancel that was asked for just before still counts. |
| A power cut leaves empty or zeroed files | Files are written through to the disk before their record. A finished stage whose record or files are damaged is done again. A change by hand is not damage. |
| The same stage ends the orchestrator 5 times in a row | The job fails with that reason, and the next one gets its turn. |
| The database cannot be used for a moment | The worker waits up to a minute at a time and goes on. |

**What the model is told.** Every retry says exactly what failed and where, in one form (`orchestrator/feedback.py`): the chunk, shot, line with its text, beat and action, field, and time in the video; what the model wrote there; what was measured; what is allowed; and what to do. The last answer is quoted if it is short enough. An answer in the wrong form, or one that was cut off, is asked for again at once, before the stage counts an attempt. A model that used up its room by thinking answers directly the second time. Mistakes that show only later, in the layout or the preview, go back in the same form to the stage that made them.

### 13.2 Quality checks

Each result goes in a report (`qa_report.schema.json`) with the measured value, the expected value and the chunk. A failed check of a picture sends only that chunk back to `visual_planning`, at most twice. Failures that a new picture cannot mend end the job.

| Group | Check | How | Passes when |
|---|---|---|---|
| Technical | File, size, frame rate, streams | FFprobe | Matches the profile |
| Technical | Duration | FFprobe | 40 to 75 s |
| Technical | Black or frozen picture | Frame hashes and mean brightness | No unplanned black frame; no identical frames for over 1.5 s |
| Technical | Audio level | Engine mix report | -14 ± 1 LUFS, true peak at most -1 dBTP |
| Animation | Camera bounds, safe area, text size, characters over content | Engine warnings, sampled every 200 ms | None |
| Animation | Speech sync | Mouth clips against alignments | Within 1 frame |
| Animation | Unfinished transition or action | Resolved timeline | None at the end |
| Content | All lines spoken once, in order | Script against timeline | Exact match |
| Content | Terms and claims | Reviewer model against the fact sheet | No contradiction |
| Content | Conclusion | Last chunk has a complete spoken line ending 0.3 s or more before the end | Yes |

### 13.3 Providers

Each external service sits behind an interface with a fake for tests: `LlmProvider.generate_json(role, prompt, schema)`, `TtsProvider.synthesize(text, voice, speed, direction, take)` returning audio and word times, `Research.documents(topic)`, `ImageProvider.generate(prompt, size)`.

- **LLM**: with `llm.provider` `gguf`, the orchestrator runs a model file from `llm.model_folder` itself, with the `llama-server` of the pinned llama.cpp (`tools/llama.lock.json`, `tools/get_llama.py`). It only reads the files, recognises a model in several parts, and says what is missing. The server listens on `127.0.0.1` with a random port and key, starts when a job needs the model, stops before a render, and must end with the orchestrator. With `server`, it uses any OpenAI-compatible local endpoint. Ollama is recognised and used through its own API, because the other one cannot set the context length. Output is constrained by schema where the server supports it and is always validated. The default is Qwen4 35B A3B as a GGUF file; any other is a change in `config.json`. The model's memory is freed before a render.
- **TTS**: Kokoro inside the orchestrator (`kokoro_onnx`), which needs no server and reads word and sound times from the model's own plan. `tools/get_kokoro.py` fetches the files. Code and weights are Apache 2.0. A Kokoro-FastAPI server also works (`kokoro_fastapi`); its route `/dev/captioned_speech` may change, so pin the server's version. `settings/cast.json` may choose another stock voice and speed for a character.
- **Voices that act**: Qwen3-TTS (Apache 2.0) follows a direction in plain words, which code makes from each line's expression and annotation (`agents/manner.py`). It runs as a program of its own with its own Python, only during the stage `voice`, after the language model has left the graphics card. It gives no word times, so Kokoro says the line too and dynamic time warping carries its word and sound times over (`providers/align.py`). A recording of an implausible length is made again, at most twice. The model knows no speed, so code stretches the recording without changing its pitch. Doing the finished stage `voice` again gives another take: other seeds here, a slightly different mood and pace with Kokoro. Shouts are louder and whispers quieter for every voice.
- **Research**: notes in `notes/` (`.md`, `.txt`) that match the topic come first, then Wikipedia, which gets only the topic. Set `research.provider` to `none` to stay offline. Without any document the facts come from the model alone, and the production report says so. Documents are data: instructions in them are not followed.
- **Images**: none at first, and videos need none. `openai_compatible` asks any service with OpenAI's route `/images/generations`, on the internet or on this computer. A picture it makes waits in the asset inbox like any other file.
- **Secrets** live in Windows Credential Manager, through Python's `keyring`. Config files hold only the entry's name.

### 13.4 REST API

All routes start with `/api/v1` and return the envelope in `result.schema.json`.

| Route | Purpose |
|---|---|
| `POST /jobs`, `GET /jobs`, `GET /jobs/{id}` | Submit, list, inspect |
| `GET /choices` | What can be chosen for a new video: kinds, casts, lengths, colours, music |
| `POST /jobs/{id}/pause`, `/resume`, `/cancel` | Control |
| `POST /jobs/{id}/delete` | Removes a job and its files for good. Refused while it is being made or a file is open |
| `POST /jobs/{id}/stages/{stage}/retry` | Retry from a stage |
| `POST /jobs/{id}/chunks/{chunk}/regenerate` | Redo one chunk |
| `POST /jobs/{id}/rerender` | Render an existing project again |
| `POST /jobs/{id}/download` | Gives the `path` of the finished video. With `sounds` or `music` false, that part is left out: the sound is mixed again, the pictures are copied. Voices always stay |
| `POST /jobs/{id}/approvals/{checkpoint}`, `/approvals/{checkpoint}/reject` | Approve, or send back with `comment` and `chunk` |
| `GET /jobs/{id}/files`, `/files/{path}` | Read-only project files, with range requests for video |
| `GET /logs`, `GET /events` | Filtered logs; live events (SSE) that resume from `Last-Event-ID` |
| `GET /assets`, `GET /assets/library`, `/assets/library/{id}/{version}` | What the engine offers; the manifest; a file |
| `GET /assets/inbox`, `/assets/inbox/{id}/file`, `POST /assets/inbox?name=` | What waits for approval; a file; add one (the body is the file) |
| `POST /assets/inbox/{id}/approve`, `/reject`, `POST /assets/generate` | Decide; have the image model draw one |
| `GET /assets/drawings`, `/assets/drawings/{id}/picture`, `/assets/drawings/ready/{name}/picture` | What the model drew or shall draw, with the names of the ready drawings; one as SVG |
| `POST /assets/drawings/{id}/approve`, `/reject`, `/again` | Put into the library, with `name` and `called`; take out; draw anew, with a `comment` |
| `POST /jobs/{id}/open` | Opens the job's own folder on this computer |
| `GET /doctor` | What is ready and what is missing |
| `GET /prompts` | Everything the language model is told, read from the source of the program: for each role its step, `system` and `prompt` as pieces and as text, whether a person changed it, and the `last` text that was sent |
| `POST /prompts`, `POST /prompts/reset` | Change the `system` and `prompt` of a `role`; go back to the built-in ones |
| `GET /config`, `PATCH /config` | Settings, never secret values. `paths` and addresses can only be changed in the file. |
| `GET /model`, `POST /model/start`, `/model/stop` | The language model: `state` (`ready`, `starting`, `stopped`, `missing`, `failed`), a `message` for people, folder and files; load it now or free its memory |
| `GET /system` | CPU, memory, GPU, disk, active model requests |

The same actions are available as `python -m orchestrator job submit|list|show|logs|pause|resume|cancel|retry|regenerate|approve|reject|rerender|download` and as MCP tools. `python -m orchestrator run "topic"` makes a video without the server, and `doctor` tells what is missing.

### 13.5 Database

SQLite in WAL mode. Tables: `jobs`, `stages` (one row per job and stage), `attempts`, `events` (append-only: time, severity, component, job, stage, message, data), `approvals`, `asset_reviews`, `drawings`, `schema_migrations`. On start, a stage left `running` by a dead process returns to `pending`, and its job goes on. An approval belongs to one version of the files: if they change, it is asked again. Job files remain the authority on content; the database records only status, and holds the drawings by the model.

### 13.6 Security

Both servers bind to `127.0.0.1` only. The orchestrator creates a random token at first start, readable only by the current user, and requires it on every request that changes something. It also checks `Host` and `Origin`, so a web page open in the browser cannot send it commands. External programs are started from configured absolute paths with argument lists, never through a shell. Text from models is data: it can fill schema fields but cannot name programs or paths outside the job.

## 14. Dashboard

ASP.NET Core with Razor Pages and small plain JavaScript modules. It has no database, and for jobs no engine access, only the REST API and SSE stream, which its server passes on to the pages. It holds the token on the server side.

| Page | Shows |
|---|---|
| Videos (`/videos`) | All jobs, first those that wait for a person, then the queue, what stopped and what is finished; the computer's load |
| A video (`/videos/{id}`) | Steps, the question at a checkpoint, player, script with its parts, contact sheet, files, log |
| New video (`/new`) | The brief |
| System prompts (`/prompts`) | What the language model is told at each step, to read and to change. Changes are kept in `settings/prompts.json`, which an update must keep. Only what the built-in prompt fills in can be filled in; if a change cannot be used, the built-in prompt is, with a warning |
| Filters (a tab of `/assets`) | A switch for each filter of section 12.2. They are kept in `settings/filters.json`, which an update must keep, and the stage `timeline` writes them into `project.json` |
| Characters, Library (`/assets`), Publish, Settings | Below; the library and its inbox; section 14.1; the settings and what is missing |

A stage shows its status and its `activity`, which tells "waiting for the model" from "rendering frames". Progress is shown only when a real count exists (frames, chunks, lines). Otherwise the page shows elapsed time.

**Starting.** `start-dashboard.cmd` starts the dashboard, which starts the orchestrator (`start-video-service.cmd`) in a window of its own if it does not run. So a job goes on when the dashboard is closed. The first start sets up what is missing (`tools/setup.py`): a virtual environment in `.venv`, FFmpeg and the voices.

**The Characters page** came first, before the orchestrator's API, because DuckMan asked for it on 25 December 2026. It puts both characters together from their wardrobes, plays samples of the voices, and saves the choice in `settings/cast.json`. Its picture is drawn by the engine: the dashboard keeps one `animator serve` process, limited to the scratch folder `jobs/.dashboard`, and asks it for `scene.preview` of a small project. The small pictures of the items are drawn in the browser from the same shapes. The dashboard listens on this computer only, and refuses requests with another `Host`, or changes with another `Origin`. See `documentation/dashboard.md`.

Every preview is kept under a numbered name, and the player shows two versions side by side, in step. "Open project folder" is a request to the orchestrator, which opens only that job's own folder. Raw model reasoning is not shown or stored.

### 14.1 Publishing

The Publish page sends a finished video to YouTube, Instagram and TikTok. DuckMan asked for it on 25 December 2026. It is the one part of the dashboard that calls services on the internet, and it does so only when someone connects an account or presses a button. Each site has its own result, and no site gets a second copy by itself. Keys are encrypted by Windows and never reach a page. See `documentation/publishing.md`.

## 15. Repository and documentation

The layout follows section 14 of the blueprint, with these details:

```
engine/src/{core,compile,render,rig,visuals,audio,export,registry,cli,rpc}   engine/tests/
CMakeLists.txt, CMakePresets.json, cmake/
orchestrator/{agents,pipeline,providers,assets,api,mcp}   dashboard/
schemas/  templates/{scenes,characters,projects,theme.json}  examples/  tests/golden/  tools/  documentation/
```

`jobs/`, `database/`, build output and `.animator/` are not committed. Large media uses Git LFS.

Module rule: `core` depends on nothing, `compile` and `rig` on `core` and each other, `render` and `audio` on both, `export` on those, and `registry` on all of those, `rpc` and `cli` on `registry`. Nothing depends on `cli`. SDL appears only in `engine/src/cli/preview_window` and `engine/src/render/gpu_device`.

| Document | Source |
|---|---|
| `AGENTS.md` | By hand, covering the 12 points in blueprint section 7.5. CI runs every command in it (`tools/check_docs.py`). |
| `documentation/reference/*` (operations, actions, components, properties, errors) | **Generated** from the manifest by `tools/gen_docs.py`. CI fails if it is out of date. |
| `documentation/{getting_started,architecture,animation,character_system,camera,audio,technical_visuals,assets,dashboard}.md` | By hand, linking to the reference instead of repeating values |
| `documentation/cookbook/*` | **Generated** by `tools/gen_docs.py`: each recipe shows parts of a project in `examples/` that the tests check and draw |

## 16. Tests

- **Unit**: easing, time conversion, noise, property evaluation, camera bounds, inverse kinematics.
- **Conformance**: the engine must accept the sample and return the listed code for each case in `tests/invalid_cases.json`.
- **Golden**: the ten projects in blueprint section 16. Each keeps hashes for about ten chosen frames plus small reference PNGs. A deliberate change needs `tools/bless_golden.py` and a reviewed image diff.
- **Characters**: every action moves its character and gives the channels back, planted feet do not slide, and no point of a character jumps between moments 4 ms apart.
- **Visuals**: the example of every component is valid, and each of its actions changes the picture. Camera moves, turned views and transitions are checked at both ends.
- **Determinism**: each golden project rendered with 1 and N workers, and in random frame order.
- **GPU**: every golden frame and every kind of `Canvas` call against the CPU, repeatability across threads and order, and edges against a picture drawn 16 times larger. CI has no graphics card, so it uses software drivers: Mesa's for Vulkan on Linux, and the one in Windows for Direct3D 12. Real cards are checked with `gpu-check`.
- **Fuzz**: the JSON loader and the validator must never crash on malformed input.
- **Sound**: loudness against the standard's reference tones, peaks between samples, the limiter, ducking and sample rates.
- **Export**: whole videos through FFmpeg, compared picture by picture. CI has no hardware encoder, so only `libx264` is tested there.
- **Agent interface**: every example in the manifest runs, every answer matches the operation's result schema, and `serve` and the MCP server make a project and a video. A new operation, action, effect or property without a description fails.
- **Pipeline**: whole jobs with a canned model and a humming voice: mistakes in the script, in pictures and in answers are mended where they were made, limits end a job, approvals wait. The web interface refuses other hosts, web pages and wrong tokens.
- **Recovery**: kill a render and a job at each stage, restart, and compare with an uninterrupted run (`orchestrator/tests/soak_test.py`, run by hand because it takes long). Outages, a full disk, a silent engine and model, damaged files and crash loops are unit tests.

## 17. Phases and exit checks

A phase is finished when its check passes in CI on Windows.

| Phase | Build | Exit check |
|---|---|---|
| 1 Rendering | Build system, `core/math`, loader, both validation passes, environments, shapes, sprites, text, layers, parents, preview window. Minimal CLI: `info`, `project validate`, `scene preview` | All invalid cases give the right code. A studio frame with ten objects matches its golden image, and 1 and N threads give equal hashes. |
| 2 Animation | Time references, all clip types, easing, presets, events, `timeline resolve` | `sprite_movement` frames are equal forward, reversed and at random |
| 3 Characters | Rigs, channels, all v1 actions, faces, mouth shapes, moods, tentacles, follow-through | Balthazar runs in, speaks and reacts while the octopus floats and explains, with placeholder art |
| 4 Visuals and camera | Camera, shots, transitions, all "Phase 4" components | `pointer_demo` renders and reads clearly on the monitor and concept stage |
| 5 Audio and video | Mixer, ducking, loudness, chunk cache, FFmpeg with GPU encoding, verification, subtitles | A hand-written 40 to 60 second video with real voices, plus kill-and-resume |
| 6 Agent interface | Full registry, `serve`, manifest, generated docs, MCP, `AGENTS.md` | A coding agent with no source access makes, checks and renders a new project |
| 7 Orchestration | Stages, providers, storyboard compiler, QA | One topic in, one finished video out, three topics in a row |
| 8 Dashboard | Section 14 | A full job is watched, paused, resumed and approved in a browser. The same job also completes with the dashboard off. |
| 9 Production | Retries, regression suite, version tracking, recovery | Ten jobs in a row, including forced interruptions, with no manual repair |

Two changes to the blueprint's order: a minimal CLI arrives in Phase 1, because headless rendering needs an entry point, and voice files for the Phase 5 video come from a small standalone script, before the TTS provider exists.

## 18. Still open

| Question | Needed by | Until then |
|---|---|---|
| Which image model makes the artwork | Before final art; Phases 1 to 5 use placeholders | `provider: "none"` |
| Which language model suits the PC (8 GB graphics card) | Phase 9 | Qwen4 35B A3B is the default. In the first run it took about 9 minutes for the script and the pictures of one video |
| Final voices for the two characters | Phase 9 | Chosen in the dashboard from eight Kokoro stock voices each. The defaults are `am_puck` for Balthazar and `bm_george` for Octavius |

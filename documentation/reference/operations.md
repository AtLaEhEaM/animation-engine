<!-- Written by tools/gen_docs.py. Do not edit: change the engine or the examples and run it again. -->

# Operations

On the command line, through `animator serve` (by name) and, where there is a tool, through MCP. Every answer is the envelope of `result.schema.json`.

| Operation | Command | MCP tool | Access |
| --- | --- | --- | --- |
| [`engine.info`](#engineinfo) | `animator info` | `get_engine_info` | read |
| [`engine.capabilities`](#enginecapabilities) | `animator capabilities [--section <section>] [--id <id>]` | `get_capabilities` | read |
| [`schema.export`](#schemaexport) | `animator schema export <kind>` | `get_schema` | read |
| [`scene.list`](#scenelist) | `animator scene list [--id <id>]` | `list_scenes` | read |
| [`character.actions`](#characteractions) | `animator character actions <id>` | `get_character_actions` | read |
| [`assets.list`](#assetslist) | `animator assets list [--type <type>]` | `list_assets` | read |
| [`assets.inspect`](#assetsinspect) | `animator assets inspect <id>` | `inspect_asset` | read |
| [`project.create`](#projectcreate) | `animator project create <dir> [--template <template>] [--id <id>] [--title <title>]` | `create_project` | write_project |
| [`project.inspect`](#projectinspect) | `animator project inspect <dir>` | `inspect_project` | read |
| [`project.validate`](#projectvalidate) | `animator project validate <dir>` | `validate_project` | read |
| [`project.migrate`](#projectmigrate) | `animator project migrate <dir> <new_dir>` |  | write_project |
| [`project.package`](#projectpackage) | `animator project package <dir>` |  | write_project |
| [`timeline.validate`](#timelinevalidate) | `animator timeline validate <file> [--project <project>]` |  | read |
| [`timeline.resolve`](#timelineresolve) | `animator timeline resolve <dir>` | `resolve_timeline` | read |
| [`scene.preview`](#scenepreview) | `animator scene preview <dir> [--at <ms>] [--profile <profile>] [--out <out>]` | `preview_frame` | render |
| [`engine.gpu_check`](#enginegpu_check) | `animator gpu-check <dir>` |  | render |
| [`audio.mix`](#audiomix) | `animator audio mix <dir> [--without <without>]` | `mix_audio` | render |
| [`render.preview`](#renderpreview) | `animator render preview <dir> [--chunk <chunk>] [--profile <profile>] [--encoder <encoder>] [--workers <number>]` | `render_preview` | render |
| [`render.final`](#renderfinal) | `animator render final <dir> [--encoder <encoder>] [--workers <number>]` | `render_final` | render |
| [`render.regenerate_chunk`](#renderregenerate_chunk) | `animator render chunk <dir> <chunk> [--profile <profile>] [--encoder <encoder>] [--workers <number>]` | `regenerate_chunk` | render |
| [`render.inspect`](#renderinspect) | `animator render inspect <dir> [--render <render>]` | `inspect_render` | read |
| [`render.cancel`](#rendercancel) | `animator render cancel <dir> [--render <render>]` | `cancel_render` | render |

## `engine.info`

Shows the engine's version, workspace, environments, project templates and operations. A good first call.

`animator info`

No parameters.

Example: `{}`

In the answer's `data`:

| Field | Value | Meaning |
| --- | --- | --- |
| `allowed` | list of string | Access classes. |
| `capability_sections` | object | Sections of engine.capabilities, with how many items each has. |
| `project_templates` | object | What each is for, by name. |
| `workspace` | string | Projects must be inside. Missing if any folder may be used. |

## `engine.capabilities`

Describes everything a project can use, with JSON Schemas and examples that work: actions, components, effects, properties, easings, error codes and more. The whole manifest is long, so ask for a section, or for one item of it.

`animator capabilities [--section <section>] [--id <id>]`

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `id` | string |  | Only this item of the section, such as "code.window" of "components". |
| `section` | string |  | Only this part, such as "actions", "components", "effects", "object_types", "transitions" or "error_codes". engine.info lists them. |

Example: `{"id": "spotlight", "section": "effects"}`

Matches capabilities.schema.json, or has only the section asked for.

## `schema.export`

Gives the JSON Schema of a file format, such as project or timeline.

`animator schema export <kind>`

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `kind` | string | needed | project, timeline, alignment, or another name from engine.info. |

Example: `{"kind": "timeline"}`

In the answer's `data`:

| Field | Value | Meaning |
| --- | --- | --- |
| `common` | object | common.schema.json, if the schema refers to it. |

## `scene.list`

Lists the environments with their marks, monitors, layers and camera presets, in coordinates, for wide and vertical videos.

`animator scene list [--id <id>]`

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `id` | string |  | Only this environment. |

Example: `{"id": "concept_stage"}`

## `character.actions`

Lists what a character can do, with parameters, channels and examples, and its expressions, moods, places and wardrobe.

`animator character actions <id>`

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `character` | string | needed | balthazar or octopus. |

Example: `{"character": "octopus"}`

In the answer's `data`:

| Field | Value | Meaning |
| --- | --- | --- |
| `wardrobe` | object | Clothes and accessories by slot, for "look" of the character's object. |

## `assets.list`

Lists the pictures, sounds and music in the library, in their newest versions.

`animator assets list [--type <type>]`

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `type` | `"sprite"`, `"sprite_sheet"`, `"background"`, `"audio_sfx"`, `"audio_music"` |  | Only this type. |

Example: `{"type": "audio_sfx"}`

## `assets.inspect`

Shows all versions of an asset, its file, and the line that pins it in a project.

`animator assets inspect <id>`

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `asset` | string | needed | The asset's ID, such as "sfx.pop". |

Example: `{"asset": "sfx.pop"}`

In the answer's `data`:

| Field | Value | Meaning |
| --- | --- | --- |
| `pin` | object | For "assets" in project.json. |

## `project.create`

Makes a new project folder from a template: a valid project.json and timeline to edit. It never replaces anything.

`animator project create <dir> [--template <template>] [--id <id>] [--title <title>]`

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `id` | string |  | The project's ID. By default made from the folder's name. |
| `project` | string | needed | The new folder. |
| `template` | string | `"lesson"` | Where to start from. engine.info lists the templates. |
| `title` | string |  | The project's title. |

Example: `{"project": "my_video", "title": "What is a pointer?"}`

In the answer's `data`:

| Field | Value | Meaning |
| --- | --- | --- |
| `project` | string | The full path of the folder. |

## `project.inspect`

Sums up a project: objects, shots, chunks, spoken lines, files and renders. It also works while the project still has mistakes.

`animator project inspect <dir>`

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `project` | string | needed | The project folder. |

Example: `{"project": "my_video"}`

## `project.validate`

Checks a project and reports every problem found, with file, line and a suggestion. Warnings do not stop a render, but should be read.

`animator project validate <dir>`

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `project` | string | needed | The project folder. |

Example: `{"project": "my_video"}`

In the answer's `data`:

| Field | Value | Meaning |
| --- | --- | --- |
| `not_checked` | list of string | What this version of the engine accepts without knowing it. |

## `project.migrate`

Copies a project to a new folder in the newest file format. The original is not changed.

`animator project migrate <dir> <new_dir>`

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `new_project` | string | needed | The new folder. |
| `project` | string | needed | The project folder. |

Example: `{"new_project": "my_video_new", "project": "my_video"}`

In the answer's `data`:

| Field | Value | Meaning |
| --- | --- | --- |
| `left_out` | list of any value | Links that lead out of the project. |
| `steps` | list of any value | Changes that were needed. Empty if the format was already the newest. |

## `project.package`

Packs a valid project into final/<id>.zip with everything needed to draw it again: its files, the finished video, the assets and fonts it uses, and a list with hashes.

`animator project package <dir>`

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `project` | string | needed | The project folder. |

Example: `{"project": "my_video"}`

## `timeline.validate`

Checks a timeline file, for example a draft beside the real one. With a project, names, times and values are checked too.

`animator timeline validate <file> [--project <project>]`

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `file` | string | needed | The timeline file. |
| `project` | string |  | The project folder it is meant for. |

Example: `{"file": "my_video/timeline/timeline.json", "project": "my_video"}`

## `timeline.resolve`

Lists the final time of every shot, clip, audio item and event in milliseconds, with references followed.

`animator timeline resolve <dir>`

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `project` | string | needed | The project folder. |

Example: `{"project": "my_video"}`

## `scene.preview`

Draws one moment of a project as a PNG. Look at a few moments of every shot before rendering a video.

`animator scene preview <dir> [--at <ms>] [--profile <profile>] [--out <out>]`

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `at_ms` | integer | `0` | The time in milliseconds. |
| `out` | string |  | A .png path inside the project folder. By default previews/frame_<ms>.png. |
| `profile` | `"draft"`, `"preview"`, `"final"` | `"final"` | Size and quality: a third of the size, half, or full. |
| `project` | string | needed | The project folder. |

Example: `{"at_ms": 1000, "profile": "preview", "project": "my_video"}`

In the answer's `data`:

| Field | Value | Meaning |
| --- | --- | --- |
| `frame_hash` | string | Equal for equal pictures. |
| `objects` | list of object with `box` (list of integer), `id` (string), `parts`? (object) | The visible objects from back to front, and the parts of components, with the box each takes up: [left, top, width, height] in pixels of the canvas, whatever the profile. Use it to line things up. Boxes of characters are rough. |
| `placeholders` | list of any value | Objects drawn as labelled boxes, because this version cannot draw them. |

## `engine.gpu_check`

Draws up to 60 frames of a project with the graphics card and the CPU, and compares looks, repeatability and speed.

`animator gpu-check <dir>`

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `project` | string | needed | The project folder. |

Example: `{"project": "my_video"}`

## `audio.mix`

Mixes the sound of a project into audio/mix.wav and measures its loudness, without drawing anything. Rendering a video does this too. With "without", it writes audio/mix_without_<what>.wav instead.

`animator audio mix <dir> [--without <without>]`

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `project` | string | needed | The project folder. |
| `without` | `"sounds"`, `"music"`, `"sounds_and_music"` |  | What to leave out. Voices always stay. |

Example: `{"project": "my_video"}`

## `render.preview`

Makes a small video with sound, of the whole project or one chunk, in previews/. Every preview gets a new number.

`animator render preview <dir> [--chunk <chunk>] [--profile <profile>] [--encoder <encoder>] [--workers <number>]`

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `chunk` | string |  | Only this chunk. |
| `encoder` | `"auto"`, `"h264_nvenc"`, `"h264_amf"`, `"h264_qsv"`, `"libx264"` | `"auto"` | Who encodes the final profile. auto takes the first that works on this computer, graphics card first. |
| `profile` | `"draft"`, `"preview"`, `"final"` | `"preview"` | Size and quality: a third of the size, half, or full. |
| `project` | string | needed | The project folder. |
| `workers` | integer, 0 to 64 | `0` | Threads that prepare frames. 0 lets the engine choose. |

Example: `{"profile": "draft", "project": "my_video"}`

Through the API, the first answer has only "started": true and the render_id. This follows in the notification render.finished.

In the answer's `data`:

| Field | Value | Meaning |
| --- | --- | --- |
| `frames_reused` | integer | Frames of chunks that looked the same as in an earlier render. |
| `streams` | object | What FFprobe found in the finished file. |

## `render.final`

Makes the finished video with sound and subtitles in final/. Chunks that look the same as before are not drawn again, also after a render that was stopped.

`animator render final <dir> [--encoder <encoder>] [--workers <number>]`

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `encoder` | `"auto"`, `"h264_nvenc"`, `"h264_amf"`, `"h264_qsv"`, `"libx264"` | `"auto"` | Who encodes the final profile. auto takes the first that works on this computer, graphics card first. |
| `project` | string | needed | The project folder. |
| `workers` | integer, 0 to 64 | `0` | Threads that prepare frames. 0 lets the engine choose. |

Example: `{"project": "my_video"}`

Through the API, the first answer has only "started": true and the render_id. This follows in the notification render.finished.

In the answer's `data`:

| Field | Value | Meaning |
| --- | --- | --- |
| `frames_reused` | integer | Frames of chunks that looked the same as in an earlier render. |
| `streams` | object | What FFprobe found in the finished file. |

## `render.regenerate_chunk`

Draws one chunk again, even if nothing changed, and puts the finished video together.

`animator render chunk <dir> <chunk> [--profile <profile>] [--encoder <encoder>] [--workers <number>]`

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `chunk` | string | needed | The chunk to draw again. |
| `encoder` | `"auto"`, `"h264_nvenc"`, `"h264_amf"`, `"h264_qsv"`, `"libx264"` | `"auto"` | Who encodes the final profile. auto takes the first that works on this computer, graphics card first. |
| `profile` | `"draft"`, `"preview"`, `"final"` | `"final"` | Size and quality: a third of the size, half, or full. |
| `project` | string | needed | The project folder. |
| `workers` | integer, 0 to 64 | `0` | Threads that prepare frames. 0 lets the engine choose. |

Example: `{"chunk": "chunk_01", "project": "my_video"}`

Through the API, the first answer has only "started": true and the render_id. This follows in the notification render.finished.

In the answer's `data`:

| Field | Value | Meaning |
| --- | --- | --- |
| `frames_reused` | integer | Frames of chunks that looked the same as in an earlier render. |
| `streams` | object | What FFprobe found in the finished file. |

## `render.inspect`

Shows how far a render is, and its files or errors once it has ended.

`animator render inspect <dir> [--render <render>]`

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `project` | string | needed | The project folder. |
| `render` | string |  | ID of the render. By default the latest one. |

Example: `{"project": "my_video"}`

In the answer's `data`:

| Field | Value | Meaning |
| --- | --- | --- |
| `status` | object | Matches render_status.schema.json. |

## `render.cancel`

Stops a running render. Its finished chunks are kept, so the next render goes on from there.

`animator render cancel <dir> [--render <render>]`

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `project` | string | needed | The project folder. |
| `render` | string |  | ID of the render. By default the latest one. |

Example: `{"project": "my_video"}`

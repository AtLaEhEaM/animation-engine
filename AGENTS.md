# For agents that make videos

This is a 2D animation engine. You write JSON that says what exists and what happens when. The engine checks it, draws it and makes an MP4 with sound and subtitles. The same project always gives the same pictures. Two characters are included, Balthazar (tired programmer) and the octopus (Lord Octavius, ID `octopus`), in a studio with monitors, with fifteen kinds of technical visuals such as code, diagrams, arrays and memory.

You never need to read or change the engine's source. Everything you can use is described by the engine itself.

`animator` below means `engine/bin/animator` in this folder (`engine\bin\animator.exe` on Windows). Run commands from this folder and keep projects in `jobs/`. Every command prints one JSON document with `ok`, `data`, `errors` and `warnings`. Progress and logs go to standard error. Add `--human` before the subcommand for text.

If you have the MCP tools `get_engine_info`, `create_project` and so on, use them instead of commands. The [operations page](documentation/reference/operations.md) shows which tool is which command. To set them up, see [getting started](documentation/getting_started.md#mcp).

## 1. Find out what there is

Never guess a name, parameter or position. Look it up.

```sh
animator info
animator capabilities --section components --id code.window
animator capabilities --section effects
animator character actions balthazar
animator scene list --id technical_studio
animator schema export timeline
```

`info` lists the sections of `capabilities`. Every example in it works as it stands. The same facts are in `documentation/reference/`, and `documentation/cookbook/` has parts of finished videos to copy.

## 2. Find assets

```sh
animator assets list
animator assets list --type audio_sfx
animator assets inspect sfx.pop
```

A project must pin every asset it uses, with its version; `assets inspect` prints the line for it. If there is no picture of something, build it from shapes, text and components. You cannot add to the library, but `audio/` in a project may hold its own voice files.

## 3. Create a project

```sh
animator project create jobs/my_video --template lesson --title "My video"
animator project inspect jobs/my_video
```

Templates: `lesson` (studio, both characters, a memory diagram, music), `vertical` (the same idea at 1080 x 1920) and `blank`. The result is valid at once, so change it step by step.

## 4. Build the timeline

`project.json` says what exists: canvas, stages, assets, objects. `timeline/timeline.json` says what happens:

- `duration_ms`, up to 60000, or the project's `export.max_duration_ms`.
- `chunks` cover the whole time without gaps. A chunk is what gets rendered again after an edit, so 5 to 10 seconds each is good.
- `shots` also follow each other without gaps. Each has a stage and a camera preset, and lasts until the next one starts.
- `clips` change things: `tween`, `keyframes`, `set`, `action`, `preset`, `effect`.
- `audio` has `dialogue`, `music` and `sfx`.

A good order of work:

1. Write what is said. Voices decide the timing.
2. Make the voices (section 5), so that the length of every line is known.
3. Lay out shots and chunks around the lines.
4. Add clips. Start them with `start_ref` from a line, a word in it or another clip, not with a number, so that they stay right when something moves.
5. Check, preview, correct.

Rules that are easy to miss:

- Two clips on the same property of an object must not overlap. Two actions of a character may overlap only on different channels: `talk`, `express` and `point` go together, `wave` and `point` with the same arm do not.
- A property keeps the value that its last clip gave it. To hide something until it appears, add a `set` at 0.
- A camera clip must end within its shot.
- An object is on the stages it names. Content on a monitor has `"parent": "main_monitor#screen"` and its own coordinates, 1600 x 900.
- Captions are a text on the layer `overlay`. Always give them `stroke` and `stroke_width`, or they vanish on bright things.
- A place in `project.json` counts on every stage the object is on. For another place on another stage, move it with a `set` at the cut, or make a second object.
- Characters stand in front of what is behind them. Look at a preview to see whether they cover it.
- `"filters": ["hand_drawn"]` or `["dots"]` in `project.json` redraws the whole picture in that style. It needs a graphics card. Use one only if the user wants it.

To see when everything happens, in milliseconds:

```sh
animator timeline resolve jobs/my_video
```

## 5. Voices

The engine plays voice files and does not make them. Put lines into `audio.dialogue` with an `id`, `speaker`, `text`, the paths `audio` and `alignment` (`audio/<id>.wav`, `audio/<id>.alignment.json`), a start and a guessed `duration_ms`. Then `tools/make_voices.py` writes both files and the real length for every line. It uses only stock voices, and by default those the user chose. `tools/get_kokoro.py` fetches the voice model once.

```text
python tools/get_kokoro.py
python tools/make_voices.py jobs/my_video
```

Without voices, a video can still have music, sounds and [captions](documentation/cookbook/captions.md).

## 6. Validate

```sh
animator project validate jobs/my_video
```

Do this after every edit. It reports all problems at once, not only the first.

## 7. Preview

```sh
animator scene preview jobs/my_video --at 2500
animator render preview jobs/my_video --chunk chunk_01
animator render preview jobs/my_video
```

`scene preview` writes a PNG to `previews/`. **Open it and look at it.** Do this for at least two moments of every shot: the engine finds broken projects, but only a picture shows an ugly one. Moving a character, a covered diagram and a word that is cut off are all quick to see. The answer's `objects` lists where every object and every part of a component is on the picture, in pixels, which helps to line things up. `render preview` makes a video of half the size.

## 8. Final video

```sh
animator render final jobs/my_video
animator render inspect jobs/my_video
```

The result is `final/video.mp4` with subtitles beside it if there is dialogue. It needs FFmpeg; on Windows, `python tools/get_ffmpeg.py` fetches it once. A chunk that looks as before is not drawn again.

To pack the project for someone else:

```sh
animator project package jobs/my_video
```

## 9. When something fails

`errors` has one entry per problem, with `code`, `message` and usually `file`, `line`, `pointer`, `clip_id`, `allowed_values` and `suggestion`. Do what the suggestion says, then validate again. [All codes](documentation/reference/errors.md) are listed with what to do. Exit codes: 0 good, 2 wrong use, 3 the project has mistakes, 4 not found, 5 to 7 rendering or files, 8 not permitted, 9 cancelled.

Warnings do not stop a render, but read them: text that is too small to read and things outside the picture are warnings.

## 10. After an interruption

Start the same render again. Finished chunks are kept and used. `render inspect` shows whether a render is still running, and `render cancel` stops it:

```sh
animator render cancel jobs/my_video
```

If one chunk looks damaged, `animator render chunk <project> <chunk>` makes it again.

**Whole jobs.** If all you have is a topic, the [production pipeline](documentation/pipeline.md) makes the video with local models: `python -m orchestrator run "How recursion works"`, or the MCP tools `submit_job`, `get_job_status` and `get_logs`. A job that was stopped goes on by itself when the orchestrator starts again. `retry_job` repeats a stage, `regenerate_job_chunk` makes one picture anew. Only a person approves.

## 11. Dashboard

The user makes videos from topics, dresses both characters and picks their voices in a [dashboard](documentation/dashboard.md). What they save is in `settings/cast.json`. `project create` already gives new projects those looks, and `tools/make_voices.py` uses those voices, so do not change either unless the user asks. For one video only, set `look` on the character in `project.json`; `animator capabilities --section characters` lists the items of every slot. Everything works without the dashboard, and its pages for jobs come in a later phase.

## 12. What you must not do

- Do not change anything outside your project folder: not the engine, `schemas/`, `templates/`, `assets/` or `examples/`. If the engine lacks something, say so in your report and find another way in the project.
- Do not edit `.animator/` or put files into the asset library.
- Do not use someone's voice, face, music or pictures without the user's word that they may be used. Do not clone voices.
- Do not call a video finished if `render final` did not answer `"ok": true`, or if you have not looked at its pictures.

The engine refuses paths outside the workspace, and operations outside its access classes (`--workspace`, `--allow`). No operation can run a program or load code.

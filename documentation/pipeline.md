# The production pipeline

A topic goes in, a finished video comes out. By default it is an absurd accusation of 40 to 75 seconds; other kinds and lengths can be chosen. Everything runs on your own computer. The rules are in [SPEC.md, section 13](../SPEC.md#13-orchestrator).

## Set it up

You need Python 3.11 or newer, the engine and FFmpeg ([getting started](getting_started.md)), and:

1. `pip install -r orchestrator\requirements.txt`
2. `python tools\get_kokoro.py` fetches the voices.
3. A language model as a GGUF file, in a folder of its own. Name the folder in the settings (`llm.model_folder`). See [the language model](#the-language-model).
   `python tools\get_llama.py` fetches llama.cpp, the program that runs it.
4. `python -m orchestrator doctor` tells what is still missing.

To change settings, copy `config.example.json` to `config.json`. The most useful ones:

| Setting | Meaning |
|---|---|
| `llm.model_folder`, `llm.model_file` | Where the GGUF files are, and which one to use if there are several. Otherwise it is the largest. |
| `llm.reasoning_effort` | `low` to `high` lets the model think where it is worth the time, such as for facts, the story, the dialogue and the review. `none`: it never thinks, which is faster and worse. |
| `llm.own_drawings` | `true` lets the model draw things that the kit does not have. Off if it is not set: small models draw badly, and the video then shows the word. |
| `asset_library.draw_missing` | `false` stops the model from drawing, after a video, what the video had no drawing for. |
| `asset_library.auto_review` | `false` lets no such drawing into the library before you approve it. |
| `llm.picture_minutes` | How long the model may draw for one video, if it may. 15 if it is not set. |
| `llm.context_tokens` | How much the model reads at once. Lower it if memory is short, but not below 12000: thoughts alone take up to 6000. |
| `tts.voices`, `tts.speeds` | Kokoro's stock voices for the two characters |
| `tts.expressive` | Voices that act: they shout, whisper and sound sad or smug as the script says. `python` is the Python of an environment with the package `qwen-tts` and PyTorch, `model` the folder of Qwen3-TTS-12Hz-1.7B-CustomVoice (4.5 GB, Apache 2.0). They need about 4 GB of a graphics card, take turns with the language model, and need 3 to 4 s for each second of speech. Then choose one of `qw_aiden`, `qw_ryan`, `qw_dylan` and `qw_fu` on the Characters page |
| `research.provider` | `wikipedia`, or `none` to stay offline |
| `research.contact` | A web address or an email that Wikipedia sees. It refuses programs that name none |
| `approvals` | Where a job waits for you: `script`, `storyboard`, `preview`, `final` |

## The language model

The engine runs the model itself. It finds the GGUF files in the folder, also a model in several parts, and only reads them. The model is loaded when a video needs it and leaves the memory again before frames are drawn. What does not fit on the graphics card runs on the processor, which is slower. The model can only be reached from this computer, with a key that is new at every start.

`python -m orchestrator doctor` and the dashboard say what is wrong: the folder does not exist, a part of the model is missing, or llama.cpp is not there. If the model does not start, the reason is in `database\model_server.log`.

To use Ollama, LM Studio or another program with an OpenAI-compatible interface instead, set `llm.provider` to `server`, `llm.endpoint` to its address and `llm.model` to the model's name there.

To let an agent such as Claude take the place of the model, set `llm.provider` to `agent`. Each question then becomes a file `<number>.json` in `llm.folder` (`database\questions`), with `role`, `system`, `prompt` and the JSON Schema of the answer. The agent writes the answer beside it, as `<number>.answer.json`. `llm.timeout_s` says how long the engine waits for it.

The log of each video says how many tokens the model read and wrote. `state\tokens.jsonl` in the job has them for every answer, also for those that could not be used. Thoughts count as written, and `thinking` says how many of the tokens they were. `reports\production_report.json` adds them up for the video and for every stage.

## Make videos

```
python -m orchestrator run "How recursion works"
python -m orchestrator run "Stacks" "Queues" "Hash tables" --vertical
python -m orchestrator run "Binary search" --detail "Use a phone book as the example." --approve script
```

Other kinds of video, with what can be chosen (`run --help` has all of it):

```
python -m orchestrator run "The last lighthouse keeper" --kind story
python -m orchestrator run "Moon Mug" --kind product --notes moon_mug.txt --length 30 --vertical --scheme "night city"
python -m orchestrator run "The weather on Mars" --kind own --form "A weather report, told like a football match" --cast balthazar
```

The video is in `jobs\<job>\final\video.mp4`. What a model does not know it may invent, so **give it facts**: put a page about the topic into `notes\`, as `.md` or `.txt`, with the topic in its name or first lines. Notes are used first, then Wikipedia. If neither has anything, the job says that the facts come from the model alone: then check the script before you publish.

`python -m orchestrator serve` works on the queue in the background and offers the [web interface](../SPEC.md#134-rest-api). `python -m orchestrator job submit "..."` adds to the queue. If the program is stopped or crashes, it goes on from the last finished stage at the next start.

## The kinds

`orchestrator/kinds.py` describes them: what each is, how it begins, goes on and ends, who is in it, and whether it has to be true. To add one, add an entry there and its name in `schemas/job.schema.json`.

`roast`, the absurd accusation, is written by `agents/writer.py` with the formula below. All others are written by `agents/freeform.py`: the material (facts, or the people and world of an invented story), an outline of scenes of about 9 seconds, then the script, five scenes at a time.

An invented video needs no facts, so nothing is looked up, and the review only asks whether it contradicts itself. In a true one every number above 12 has to be in the material, in a product clip every number above 2.

## The formula

Every absurd accusation has the same form, so that it works for any topic:

1. **Statement**: Octavius accuses Balthazar of something that beginners do. "You just ..."
2. **Consequence**: something absurd that this leads to. Swearing is welcome.
3. **Steps**: three or four moments that show why, each worse than the last, with a clock and a counter.
4. **Fix**: how to avoid it.
5. **Lesson**: a joke that comes back, and one sentence to remember.

The model first invents the story (`script\plan.json`), then writes the dialogue. It gives a rate, such as 100 boxes a second, and code calculates the counter of every step and writes the line that announces it, so what is said, shown and true agree. In `script.json` every line names its `part`, and the first line of a step has a `gauge` with `clock`, `count` and `unit`. Lines that are too long, too polite, repeated or not complete go back to the model one by one, with the reason; the rest of the script stays.

## What a job makes

| Files | Made by |
|---|---|
| `brief/fact_sheet.json` | The model, from the documents |
| `script/plan.json` | The model: accusation, consequence, steps, fix and running joke. Code calculates the counter. |
| `script/script.md`, `script.json`, `script_review.json` | The model. Code checks every line. |
| `script/story_chunks.json` | Code groups the lines, the model invents one comparison for the video and a picture for each part |
| `audio/` | Kokoro |
| `storyboard/storyboard.json` | Code finds the drawing of what the model named (`orchestrator/pictures`) and plans shots, acting and sounds |
| `project.json`, `timeline/` | Code. An ordinary [animation project](animation.md). |
| `previews/contact_sheet.png` | One picture for every second |
| `reports/` | The checks, and what was used to make the video |
| `final/` | Video, subtitles, thumbnail |

## If you do not like something

| You want | Do |
|---|---|
| Another script | `job retry <job> script` |
| Another picture in one part | `job regenerate <job> chunk_03 --comment "Show only three boxes."` |
| To decide before it goes on | `run ... --approve script`, then `job approve <job> script` or `job reject <job> script --comment "Funnier."` |
| To change something yourself | Edit `storyboard\storyboard.json` or `project.json`, then `job retry <job> timeline` or `job rerender <job>` |
| To know what went wrong | `job show <job>`, `job logs <job>`, with `--full` also every prompt and answer |

All commands begin with `python -m orchestrator`.

## If something breaks

Most of it mends itself. If the model's server is away, memory is short or the disk is full, the job waits for up to 30 minutes and says so in its log (`limits.wait_for_services_s` changes that). A program that hangs is started again. After a crash or a power cut, start the video service again and the job goes on from its last finished stage.

A job that failed says why. When the reason is gone, press Try again in the dashboard, or use `job retry <job>`. What was finished before is kept.

The model is told what was wrong as well: the line or picture, the value it wrote, the limit, and what to change. `job logs <job> --full` shows it.

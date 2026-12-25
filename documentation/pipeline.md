# The production pipeline

A topic goes in, a finished video of 40 to 60 seconds comes out. Everything runs on your own computer. The rules are in [SPEC.md, section 13](../SPEC.md#13-orchestrator).

## Set it up

You need Python 3.11 or newer, the engine and FFmpeg ([getting started](getting_started.md)), and:

1. `pip install -r orchestrator\requirements.txt`
2. `python tools\get_kokoro.py` fetches the voices.
3. [Ollama](https://ollama.com), and in it a language model: `ollama pull qwen3.5:9b`. It takes about 7 GB of graphics memory; with less, Ollama uses the processor too, which is slower.
4. `python -m orchestrator doctor` tells what is still missing.

To change settings, copy `config.example.json` to `config.json`. The most useful ones:

| Setting | Meaning |
|---|---|
| `llm.model` | Any model that Ollama has. A larger one writes better scripts. |
| `llm.endpoint` | Another server with an OpenAI-compatible interface, for example LM Studio |
| `tts.voices`, `tts.speeds` | Kokoro's stock voices for the two characters |
| `research.provider` | `wikipedia`, or `none` to stay offline |
| `approvals` | Where a job waits for you: `script`, `storyboard`, `preview`, `final` |

## Make videos

```
python -m orchestrator run "How recursion works"
python -m orchestrator run "Stacks" "Queues" "Hash tables" --vertical
python -m orchestrator run "Binary search" --detail "Use a phone book as the example." --approve script
```

The video is in `jobs\<job>\final\video.mp4`. What a model does not know it may invent, so **give it facts**: put a page about the topic into `notes\`, as `.md` or `.txt`, with the topic in its name or first lines. Notes are used first, then Wikipedia. If neither has anything, the job says that the facts come from the model alone: then check the script before you publish.

`python -m orchestrator serve` works on the queue in the background and offers the [web interface](../SPEC.md#134-rest-api). `python -m orchestrator job submit "..."` adds to the queue. If the program is stopped or crashes, it goes on from the last finished stage at the next start.

## What a job makes

| Files | Made by |
|---|---|
| `brief/fact_sheet.json` | The model, from the documents |
| `script/script.md`, `script.json`, `script_review.json` | The model. Code checks the length. |
| `script/story_chunks.json` | Code groups the lines, the model picks the kind of picture |
| `audio/` | Kokoro |
| `storyboard/storyboard.json` | The model fills in the pictures, code plans shots, acting and sounds |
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

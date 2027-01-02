# Install on Linux

For CachyOS and other Arch systems. Paste this one line, which is also in `INSTALL-CACHYOS.txt`, into a terminal:

```
curl -fL https://github.com/AtLaEhEaM/animation-engine/releases/latest/download/install.sh -o /tmp/animation-engine-install.sh && bash /tmp/animation-engine-install.sh
```

It installs the engine into `~/AnimationEngine` and starts it. It works in fish and bash. Run it again to update; videos, settings and artwork that was added are kept.

It downloads about 1 GB: the engine, a Python of its own with packages, FFmpeg, llama.cpp and the Kokoro voices. It never downloads a language model. Instead it looks for `.gguf` files on every drive, also on those of Windows, which it connects for reading only. If it finds Qwen3-TTS too, it gets another 3 GB of packages for these voices.

Afterwards, in a terminal:

| Command | What it does |
|---|---|
| `~/AnimationEngine/animation-engine` | starts the engine and opens the dashboard. It is in the menu too |
| `~/AnimationEngine/animation-engine model 8b` | uses the model with 8b in its name, `35b` the other one. Without a name it shows a list |
| `~/AnimationEngine/animation-engine voices` | sets up the voices that act, if they were not found before |
| `~/AnimationEngine/animation-engine stop` | stops the dashboard and the video service |
| `~/AnimationEngine/animation-engine report` | writes `report.txt`, to send when something does not work. It holds names of folders and your settings, but no keys |

A video goes on when you close the window of the dashboard. `stop` ends that too, and the next start goes on where it was.

The language model runs on the graphics card through Vulkan. To use your own llama.cpp instead, for example one with CUDA, set `paths.llama_server` in `config.json`.

Connecting accounts on the Publish page works only on Windows so far.

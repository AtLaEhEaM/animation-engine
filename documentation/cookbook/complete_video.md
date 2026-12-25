<!-- Written by tools/gen_docs.py. Do not edit: change the engine or the examples and run it again. -->

# Make a complete video

From [`examples/memory_leak`](../../examples/memory_leak/project.json).

This project is a finished 52-second lesson with voices, music, sound effects and captions. It cuts on the beat of the music, 120 beats per minute, so shots start at multiples of 500 ms. Captions are one text object on the layer `overlay`, whose words change with the voice, with an edge that keeps them readable on any picture.

Objects in `project.json`:

```json
{
  "id": "caption",
  "type": "text",
  "text": " ",
  "style": "title",
  "size": 84,
  "stages": [
    "studio",
    "word",
    "heap",
    "loop",
    "title",
    "chart",
    "ram",
    "crash",
    "fix",
    "smart",
    "clean",
    "sum"
  ],
  "layer": "overlay",
  "transform": {
    "position": [
      960,
      950
    ]
  },
  "color": "#FFFFFF",
  "stroke": "#0A0D12",
  "stroke_width": 20
}
```

In the timeline, under `audio.dialogue`:

```json
{
  "id": "hook",
  "speaker": "balthazar",
  "text": "My computer just died. Again.",
  "audio": "audio/hook.wav",
  "alignment": "audio/hook.alignment.json",
  "start_ms": 300,
  "duration_ms": 2349
}
```

In the timeline, under `audio.music`:

```json
{"id": "groove", "asset": "music.groove_120", "start_ms": 0, "duration_ms": 52000, "loop": true, "gain_db": -2, "fade_out_ms": 1500}
```

In the timeline, under `audio.sfx`:

```json
{"id": "fx_whoosh_01", "asset": "sfx.whoosh", "start_ms": 3840, "gain_db": -5}
```

Clips in the timeline:

```json
{
  "id": "caption_text_01",
  "type": "set",
  "target": "caption",
  "property": "text",
  "start_ref": {
    "ref": "hook",
    "edge": "start",
    "word": 0
  },
  "value": "My computer"
}
```

```json
{
  "id": "caption_text_02",
  "type": "set",
  "target": "caption",
  "property": "text",
  "start_ref": {
    "ref": "hook",
    "edge": "start",
    "word": 2
  },
  "value": "just DIED"
}
```

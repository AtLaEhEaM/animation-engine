<!-- Written by tools/gen_docs.py. Do not edit: change the engine or the examples and run it again. -->

# Make a character talk

From [`examples/character_demo`](../../examples/character_demo/project.json).

A line needs a WAV file and an alignment with the time of every word. `tools/make_voices.py` makes both from the line's text. `talk` moves the mouth: start it with the line and give it the same length. `express` and `gesture` use other channels, so they can run at the same time.

In the timeline, under `audio.dialogue`:

```json
{
  "id": "line_01",
  "speaker": "balthazar",
  "text": "Quick question! What is a pointer, and why does everybody fear it?",
  "audio": "audio/line_01.wav",
  "alignment": "audio/line_01.alignment.json",
  "start_ms": 1300,
  "duration_ms": 3300,
  "gain_db": 0
}
```

Clips in the timeline:

```json
{
  "id": "b_talk_1",
  "type": "action",
  "target": "balthazar",
  "action": "talk",
  "duration_ms": 3300,
  "start_ref": {
    "ref": "line_01",
    "edge": "start",
    "offset_ms": 0
  },
  "params": {
    "line": "line_01"
  }
}
```

```json
{
  "id": "b_excited",
  "type": "action",
  "target": "balthazar",
  "action": "express",
  "duration_ms": 250,
  "start_ms": 0,
  "params": {
    "expression": "excited"
  }
}
```

```json
{
  "id": "b_gesture",
  "type": "action",
  "target": "balthazar",
  "action": "gesture",
  "duration_ms": 950,
  "start_ms": 1500,
  "params": {
    "arm": "both",
    "energy": 0.8
  }
}
```

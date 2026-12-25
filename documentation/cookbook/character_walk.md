<!-- Written by tools/gen_docs.py. Do not edit: change the engine or the examples and run it again. -->

# Make a character walk or run

From [`examples/character_demo`](../../examples/character_demo/project.json).

`run_to` and `walk_to` go to a mark of the environment or to a position. The engine works out the steps, so feet do not slide. Choose a duration that gives a natural speed, or `project validate` warns with `W_UNNATURAL_SPEED`. Each step emits the event `footstep`, which `audio_mix.event_sounds` can turn into a sound.

Objects in `project.json`:

```json
{
  "id": "balthazar",
  "type": "character",
  "character": "balthazar",
  "stages": [
    "studio"
  ],
  "facing": "right",
  "expression": "neutral",
  "transform": {
    "mark": "left_offscreen"
  }
}
```

Clips in the timeline:

```json
{
  "id": "b_run_in",
  "type": "action",
  "target": "balthazar",
  "action": "run_to",
  "duration_ms": 1100,
  "start_ms": 100,
  "params": {
    "mark": "left_default"
  }
}
```

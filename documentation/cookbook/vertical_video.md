<!-- Written by tools/gen_docs.py. Do not edit: change the engine or the examples and run it again. -->

# Make a vertical video

From [`examples/vertical_demo`](../../examples/vertical_demo/project.json).

Set the canvas to 1080 x 1920. The environments have a layout for it with the same names of marks and monitors. `project create --template vertical` starts from one.

In `project.json`:

```json
{"canvas": {"width": 1080, "height": 1920, "fps": {"num": 30, "den": 1}, "background": "#10151C"}}
```

Shots in the timeline:

```json
{"id": "hook", "stage": "studio", "preset": "studio_wide", "start_ms": 0}
```

```json
{
  "id": "word",
  "stage": "studio",
  "preset": "character_closeup",
  "start_ms": 1500,
  "subject": "balthazar",
  "transition_in": {
    "type": "cut",
    "duration_ms": 0
  }
}
```

```json
{"id": "line", "stage": "studio", "preset": "monitor_closeup", "start_ms": 2500, "transition_in": {"type": "cut", "duration_ms": 0}}
```

```json
{"id": "heap", "stage": "heap", "preset": "concept_stage", "start_ms": 4000, "transition_in": {"type": "cut", "duration_ms": 0}}
```

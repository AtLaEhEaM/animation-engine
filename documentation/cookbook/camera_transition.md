<!-- Written by tools/gen_docs.py. Do not edit: change the engine or the examples and run it again. -->

# Move the camera, and go from shot to shot

From [`examples/visuals_demo`](../../examples/visuals_demo/project.json).

Every shot starts from its preset. Camera clips change it within the shot and must end with it. A transition runs in the first moments of the new shot, so the cut itself stays on its beat.

Shots in the timeline:

```json
{"id": "shot_hook", "stage": "studio", "preset": "studio_wide", "start_ms": 0}
```

```json
{"id": "shot_fix", "stage": "fix", "preset": "concept_stage", "start_ms": 2000, "transition_in": {"type": "dissolve", "duration_ms": 250}}
```

```json
{"id": "shot_run", "stage": "run", "preset": "concept_stage", "start_ms": 4000, "transition_in": {"type": "wipe_left", "duration_ms": 250}}
```

```json
{"id": "shot_cells", "stage": "cells", "preset": "concept_stage", "start_ms": 6000, "transition_in": {"type": "cut", "duration_ms": 0}}
```

Clips in the timeline:

```json
{
  "id": "c02_focus",
  "type": "action",
  "target": "camera",
  "action": "focus",
  "start_ms": 750,
  "duration_ms": 750,
  "params": {
    "at": "search",
    "margin": 40
  }
}
```

```json
{
  "id": "c06_dramatic_zoom",
  "type": "action",
  "target": "camera",
  "action": "dramatic_zoom",
  "start_ms": 3000,
  "duration_ms": 400,
  "params": {
    "zoom": 1.12
  }
}
```

```json
{
  "id": "c22_follow",
  "type": "action",
  "target": "camera",
  "action": "follow",
  "start_ms": 10000,
  "duration_ms": 2000,
  "params": {
    "target": "graph",
    "smoothing_ms": 200
  }
}
```

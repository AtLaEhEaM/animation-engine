<!-- Written by tools/gen_docs.py. Do not edit: change the engine or the examples and run it again. -->

# Actions of the characters and the camera

Clips of the type `action` in the timeline. Two actions of one character may overlap only if they use different channels. Arms and tentacles that an action moves only for show give way to other actions. The actions of technical visuals are in [components](components.md).

**balthazar** has the expressions `neutral`, `confused`, `worried`, `excited`, `angry`, `surprised`, `exhausted`, `smug`, `panicked`, and the places `bag_left`, `bag_line_left`, `bag_line_right`, `bag_right`, `button_1`, `button_2`, `button_3`, `center`, `chin`, `crown`, `ear`, `face`, `feet`, `foot_left`, `foot_right`, `forearm_left`, `forearm_right`, `hair_back`, `hair_front`, `hair_shine`, `hand_left`, `hand_right`, `head`, `mug`, `mug_handle`, `mug_text`, `neck`, `nose`, `pelvis`, `pencil`, `pencil_rubber`, `pencil_tip`, `pocket`, `pocket_card`, `seam`, `shin_left`, `shin_right`, `shirt`, `sole_left`, `sole_right`, `stool`, `stubble`, `thigh_left`, `thigh_right`, `torso`, `upper_arm_left`, `upper_arm_right`, `watch`, `watch_face`, written `balthazar#bag_left`.

**octopus** has the expressions `neutral`, `happy`, `excited`, `smug`, `annoyed`, `confused`, `focused`, `shocked`, `satisfied`, the moods `green`, `purple`, `red`, `yellow`, and the places `body`, `bow_knot`, `bow_left`, `bow_right`, `center`, `chin`, `face`, `feet`, `hat`, `hat_band`, `hat_brim`, `hat_shine`, `head`, `moustache`, `shine`, `tentacle_tip_1`, `tentacle_tip_2`, `tentacle_tip_3`, `tentacle_tip_4`, `tentacle_tip_5`, `tentacle_tip_6`, `tentacle_tip_7`, `tentacle_tip_8`, written `octopus#body`.

## `check_watch`

Looks at the watch on the left arm.

Who: balthazar. Channels: `arm_left`, `head`, `eyes`.

No parameters.

```json
{"action": "check_watch", "duration_ms": 1000, "id": "balthazar_check_watch", "start_ms": 0, "target": "balthazar", "type": "action"}
```

## `explain`

Moves body and tentacles to the words of a dialogue line, as a speaker does with the hands.

Who: octopus. Channels: `body`, `tentacle_1`, `tentacle_2`, `tentacle_7`, `tentacle_8`.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `energy` | number, 0 to 1 | `0.6` | How large the movements are. |
| `line` | string | needed | ID of a dialogue line of this character. |

```json
{
  "action": "explain",
  "duration_ms": 1000,
  "id": "octopus_explain",
  "params": {
    "line": "line_02"
  },
  "start_ms": 0,
  "target": "octopus",
  "type": "action"
}
```

## `express` (balthazar)

Changes the face and keeps it. The duration is that of the change; 250 ms looks natural.

Who: balthazar. Channels: `face`.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `expression` | `"neutral"`, `"confused"`, `"worried"`, `"excited"`, `"angry"`, `"surprised"`, `"exhausted"`, `"smug"`, `"panicked"` | needed | Name of the face. |
| `intensity` | number, 0 to 1 | `1` | How strong the expression is. |

```json
{
  "action": "express",
  "duration_ms": 250,
  "id": "balthazar_express",
  "params": {
    "expression": "confused"
  },
  "start_ms": 0,
  "target": "balthazar",
  "type": "action"
}
```

## `express` (octopus)

Changes the face and keeps it. The duration is that of the change; 250 ms looks natural.

Who: octopus. Channels: `face`.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `expression` | `"neutral"`, `"happy"`, `"excited"`, `"smug"`, `"annoyed"`, `"confused"`, `"focused"`, `"shocked"`, `"satisfied"` | needed | Name of the face. |
| `intensity` | number, 0 to 1 | `1` | How strong the expression is. |

```json
{
  "action": "express",
  "duration_ms": 250,
  "id": "octopus_express",
  "params": {
    "expression": "confused"
  },
  "start_ms": 0,
  "target": "octopus",
  "type": "action"
}
```

## `float`

Bobs up and down on the spot.

Who: octopus. Channels: `root`, `body`.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `amplitude` | number, 0 to 200 | `24` | How far it moves from the middle. In world units. |
| `period_ms` | number, 300 to 20000 | `2400` | Time of one rise and fall. In ms. |

```json
{"action": "float", "duration_ms": 1000, "id": "octopus_float", "params": {"amplitude": 30}, "start_ms": 0, "target": "octopus", "type": "action"}
```

## `float_to`

Floats to a place.

Who: octopus. Channels: `root`, `body`.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `mark` | string |  | A named place of the environment, from "scene list". Give this or "position". |
| `position` | [x, y] |  | A point, [x, y]. Give this or "mark". |

```json
{
  "action": "float_to",
  "duration_ms": 1000,
  "id": "octopus_float_to",
  "params": {
    "mark": "right_near_monitor"
  },
  "start_ms": 0,
  "target": "octopus",
  "type": "action"
}
```

## `gesture`

Moves the hands as people do while they talk.

Who: balthazar. Channels: `arm`.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `arm` | `"left"`, `"right"`, `"both"` | `"both"` | Which arm. |
| `energy` | number, 0 to 1 | `0.6` | How large the movements are. |
| `hand` | `"auto"`, `"relaxed"`, `"open"`, `"fist"`, `"point"` | `"auto"` | How the hand is held. "auto" opens it on the strong beats. |

```json
{
  "action": "gesture",
  "duration_ms": 1000,
  "id": "balthazar_gesture",
  "params": {
    "arm": "right"
  },
  "start_ms": 0,
  "target": "balthazar",
  "type": "action"
}
```

## `idle`

Stands still, breathing and blinking. Characters do this by themselves unless "auto_idle" is false.

No parameters.

```json
{"action": "idle", "duration_ms": 1000, "id": "balthazar_idle", "start_ms": 0, "target": "balthazar", "type": "action"}
```

## `jump` (balthazar)

Jumps on the spot.

Who: balthazar. Channels: `root`, `body`, `legs`.

Events: `landed`.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `height` | number, 10 to 600 | `120` | How high. In world units. |

```json
{"action": "jump", "duration_ms": 1000, "id": "balthazar_jump", "params": {"height": 160}, "start_ms": 0, "target": "balthazar", "type": "action"}
```

## `jump` (octopus)

Jumps on the spot.

Who: octopus. Channels: `root`, `body`.

Events: `landed`.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `height` | number, 10 to 600 | `120` | How high. In world units. |

```json
{"action": "jump", "duration_ms": 1000, "id": "octopus_jump", "params": {"height": 160}, "start_ms": 0, "target": "octopus", "type": "action"}
```

## `lean`

Leans back, after walking to the place if one is given.

Who: balthazar. Channels: `root`, `body`, `legs`.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `mark` | string |  | A named place of the environment, from "scene list". Give this or "position". |
| `position` | [x, y] |  | A point, [x, y]. Give this or "mark". |

```json
{"action": "lean", "duration_ms": 1000, "id": "balthazar_lean", "start_ms": 0, "target": "balthazar", "type": "action"}
```

## `look_at` (balthazar)

Turns the eyes, and Balthazar's head, to something.

Who: balthazar. Channels: `eyes`, `head`.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `at` | string | needed | An object, a place on it such as "octopus#head", a part of a component, or "camera". |

```json
{
  "action": "look_at",
  "duration_ms": 1000,
  "id": "balthazar_look_at",
  "params": {
    "at": "main_monitor"
  },
  "start_ms": 0,
  "target": "balthazar",
  "type": "action"
}
```

## `look_at` (octopus)

Turns the eyes, and Balthazar's head, to something.

Who: octopus. Channels: `eyes`.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `at` | string | needed | An object, a place on it such as "octopus#head", a part of a component, or "camera". |

```json
{
  "action": "look_at",
  "duration_ms": 1000,
  "id": "octopus_look_at",
  "params": {
    "at": "main_monitor"
  },
  "start_ms": 0,
  "target": "octopus",
  "type": "action"
}
```

## `point` (balthazar)

Points at something.

Who: balthazar. Channels: `arm`.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `arm` | `"left"`, `"right"` | `"right"` | Which arm. |
| `at` | string | needed | An object such as "octopus", a place on it such as "octopus#head", or a part of a component such as "memory#block_a". |

```json
{
  "action": "point",
  "duration_ms": 1000,
  "id": "balthazar_point",
  "params": {
    "at": "main_monitor"
  },
  "start_ms": 0,
  "target": "balthazar",
  "type": "action"
}
```

## `point` (octopus)

Points at something.

Who: octopus. Channels: `tentacle`.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `at` | string | needed | An object such as "octopus", a place on it such as "octopus#head", or a part of a component such as "memory#block_a". |
| `tentacle` | integer, 1 to 8 | `8` | Which tentacle: 1 to 4 hang on the left from the outside in, 5 to 8 on the right from the inside out. That is while the octopus faces right. While it faces left, as is usual on the right side of the studio, the sides are swapped, so 8 is the outermost on the left. |

```json
{
  "action": "point",
  "duration_ms": 1000,
  "id": "octopus_point",
  "params": {
    "at": "main_monitor"
  },
  "start_ms": 0,
  "target": "octopus",
  "type": "action"
}
```

## `react` (balthazar)

A whole-body reaction. Add express for the face.

Who: balthazar. Channels: `body`, `head`, `arm_left`, `arm_right`.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `kind` | `"surprised"`, `"annoyed"`, `"delighted"`, `"confused"` | needed | What the reaction shows. |

```json
{
  "action": "react",
  "duration_ms": 1000,
  "id": "balthazar_react",
  "params": {
    "kind": "surprised"
  },
  "start_ms": 0,
  "target": "balthazar",
  "type": "action"
}
```

## `react` (octopus)

A whole-body reaction. Add express for the face.

Who: octopus. Channels: `body`, `tentacle_3`, `tentacle_4`, `tentacle_5`, `tentacle_6`.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `kind` | `"surprised"`, `"annoyed"`, `"delighted"`, `"confused"` | needed | What the reaction shows. |

```json
{"action": "react", "duration_ms": 1000, "id": "octopus_react", "params": {"kind": "surprised"}, "start_ms": 0, "target": "octopus", "type": "action"}
```

## `run`

Runs on the spot.

Who: balthazar. Channels: `body`, `legs`, `arm_left`, `arm_right`.

Events: `footstep`.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `speed` | number, 50 to 1400 | `850` | How fast the legs move. In world units per second. |

```json
{"action": "run", "duration_ms": 1000, "id": "balthazar_run", "params": {"speed": 900}, "start_ms": 0, "target": "balthazar", "type": "action"}
```

## `run_to`

Runs to a place. Choose a duration that gives 500 to 1400 units per second.

Who: balthazar. Channels: `root`, `body`, `legs`, `arm_left`, `arm_right`.

Events: `footstep`.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `mark` | string |  | A named place of the environment, from "scene list". Give this or "position". |
| `position` | [x, y] |  | A point, [x, y]. Give this or "mark". |

```json
{
  "action": "run_to",
  "duration_ms": 400,
  "id": "balthazar_run_to",
  "params": {
    "mark": "left_near_monitor"
  },
  "start_ms": 0,
  "target": "balthazar",
  "type": "action"
}
```

## `set_mood`

Changes the octopus's colour and keeps it. The duration is that of the change.

Who: octopus. Channels: `mood`.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `mood` | `"red"`, `"yellow"`, `"purple"`, `"green"` | needed | red: frustration, warning. yellow: excitement, curiosity. purple: confidence, explaining. green: calm, approval. |

```json
{
  "action": "set_mood",
  "duration_ms": 250,
  "id": "octopus_set_mood",
  "params": {
    "mood": "yellow"
  },
  "start_ms": 0,
  "target": "octopus",
  "type": "action"
}
```

## `shrug`

Lifts the shoulders and shows empty hands.

Who: balthazar. Channels: `body`, `head`, `arm_left`, `arm_right`.

No parameters.

```json
{"action": "shrug", "duration_ms": 1000, "id": "balthazar_shrug", "start_ms": 0, "target": "balthazar", "type": "action"}
```

## `sit`

Sits down on a stool that appears, after walking to the place if one is given.

Who: balthazar. Channels: `root`, `body`, `legs`.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `mark` | string |  | A named place of the environment, from "scene list". Give this or "position". |
| `position` | [x, y] |  | A point, [x, y]. Give this or "mark". |

```json
{"action": "sit", "duration_ms": 1000, "id": "balthazar_sit", "start_ms": 0, "target": "balthazar", "type": "action"}
```

## `talk`

Moves the mouth to a dialogue line. Use the start and length of the line.

Who: balthazar, octopus. Channels: `mouth`.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `line` | string | needed | ID of a dialogue line of this character. |

```json
{"action": "talk", "duration_ms": 1000, "id": "balthazar_talk", "params": {"line": "line_01"}, "start_ms": 0, "target": "balthazar", "type": "action"}
```

## `think` (balthazar)

Brings a hand or tentacle to the chin and looks away.

Who: balthazar. Channels: `arm`, `head`.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `arm` | `"left"`, `"right"` | `"right"` | Which arm. |

```json
{"action": "think", "duration_ms": 1000, "id": "balthazar_think", "start_ms": 0, "target": "balthazar", "type": "action"}
```

## `think` (octopus)

Brings a hand or tentacle to the chin and looks away.

Who: octopus. Channels: `tentacle`, `body`.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `tentacle` | integer, 1 to 8 | `8` | Which tentacle: 1 to 4 hang on the left from the outside in, 5 to 8 on the right from the inside out. That is while the octopus faces right. While it faces left, as is usual on the right side of the studio, the sides are swapped, so 8 is the outermost on the left. |

```json
{"action": "think", "duration_ms": 1000, "id": "octopus_think", "start_ms": 0, "target": "octopus", "type": "action"}
```

## `walk`

Walks on the spot.

Who: balthazar. Channels: `body`, `legs`, `arm_left`, `arm_right`.

Events: `footstep`.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `speed` | number, 50 to 1400 | `320` | How fast the legs move. In world units per second. |

```json
{"action": "walk", "duration_ms": 1000, "id": "balthazar_walk", "params": {"speed": 300}, "start_ms": 0, "target": "balthazar", "type": "action"}
```

## `walk_to`

Walks to a place. Choose a duration that gives 150 to 500 units per second.

Who: balthazar. Channels: `root`, `body`, `legs`, `arm_left`, `arm_right`.

Events: `footstep`.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `mark` | string |  | A named place of the environment, from "scene list". Give this or "position". |
| `position` | [x, y] |  | A point, [x, y]. Give this or "mark". |

```json
{
  "action": "walk_to",
  "duration_ms": 1000,
  "id": "balthazar_walk_to",
  "params": {
    "mark": "left_near_monitor"
  },
  "start_ms": 0,
  "target": "balthazar",
  "type": "action"
}
```

## `wave` (balthazar)

Waves.

Who: balthazar. Channels: `arm`.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `arm` | `"left"`, `"right"` | `"right"` | Which arm. |

```json
{"action": "wave", "duration_ms": 1000, "id": "balthazar_wave", "start_ms": 0, "target": "balthazar", "type": "action"}
```

## `wave` (octopus)

Waves.

Who: octopus. Channels: `tentacle`.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `tentacle` | integer, 1 to 8 | `8` | Which tentacle: 1 to 4 hang on the left from the outside in, 5 to 8 on the right from the inside out. That is while the octopus faces right. While it faces left, as is usual on the right side of the studio, the sides are swapped, so 8 is the outermost on the left. |

```json
{"action": "wave", "duration_ms": 1000, "id": "octopus_wave", "start_ms": 0, "target": "octopus", "type": "action"}
```

## `dramatic_zoom`

Zooms in with a rush.

Who: camera. Channels: `zoom`.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `zoom` | number, 1 to 8 | `1.5` | Factor on the zoom there is. |

```json
{
  "action": "dramatic_zoom",
  "duration_ms": 1000,
  "id": "camera_dramatic_zoom",
  "params": {
    "zoom": 1.6
  },
  "start_ms": 0,
  "target": "camera",
  "type": "action"
}
```

## `focus`

Moves and zooms until something fills the picture.

Who: camera. Channels: `center`, `zoom`.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `at` | string | needed | An object such as "octopus", a place on it such as "octopus#head", or a part of a component such as "memory#block_a". |
| `margin` | number, 0 to 1000 | `80` | Room left around the thing. In world units. |

```json
{
  "action": "focus",
  "duration_ms": 1000,
  "id": "camera_focus",
  "params": {
    "at": "main_monitor",
    "margin": 60
  },
  "start_ms": 0,
  "target": "camera",
  "type": "action"
}
```

## `follow`

Keeps a moving thing in the middle during the clip.

Who: camera. Channels: `center`.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `smoothing_ms` | number, 0 to 3000 | `400` | Time over which the target's position is averaged. In ms. |
| `target` | string | needed | What to follow: an object, or a place on it. |

```json
{
  "action": "follow",
  "duration_ms": 1000,
  "id": "camera_follow",
  "params": {
    "target": "balthazar"
  },
  "start_ms": 0,
  "target": "camera",
  "type": "action"
}
```

## `pan_to`

Moves the camera until something is in the middle.

Who: camera. Channels: `center`.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `at` | string | needed | An object such as "octopus", a place on it such as "octopus#head", or a part of a component such as "memory#block_a". |

```json
{
  "action": "pan_to",
  "duration_ms": 1000,
  "id": "camera_pan_to",
  "params": {
    "at": "main_monitor"
  },
  "start_ms": 0,
  "target": "camera",
  "type": "action"
}
```

## `reset`

Goes back to the shot's preset.

Who: camera. Channels: `center`, `zoom`, `rotation`.

No parameters.

```json
{"action": "reset", "duration_ms": 1000, "id": "camera_reset", "start_ms": 0, "target": "camera", "type": "action"}
```

## `shake`

Shakes the picture during the clip.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `amplitude` | number, 0 to 200 | `14` | How far it moves from the middle. In world units. |
| `frequency` | number, 0.5 to 30 | `9` | Shakes per second. In Hz. |

```json
{"action": "shake", "duration_ms": 1000, "id": "camera_shake", "params": {"amplitude": 18}, "start_ms": 0, "target": "camera", "type": "action"}
```

## `wobble`

Sways a little for the whole clip, as if a person held the camera.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `amplitude` | number, 0 to 200 | `7` | How far it moves from the middle. In world units. |
| `frequency` | number, 0.1 to 30 | `0.5` | Shakes per second. In Hz. |
| `tilt` | number, 0 to 10 | `0.35` | How far it leans to either side. In degrees. |

```json
{"action": "wobble", "duration_ms": 1000, "id": "camera_wobble", "params": {"amplitude": 10}, "start_ms": 0, "target": "camera", "type": "action"}
```

## `zoom_to`

Changes the zoom and keeps it.

Who: camera. Channels: `zoom`.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `zoom` | number, 1 to 8 | needed | 1 shows the whole canvas, 2 half of it. |

```json
{"action": "zoom_to", "duration_ms": 1000, "id": "camera_zoom_to", "params": {"zoom": 1.4}, "start_ms": 0, "target": "camera", "type": "action"}
```

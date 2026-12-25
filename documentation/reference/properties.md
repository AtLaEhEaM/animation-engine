<!-- Written by tools/gen_docs.py. Do not edit: change the engine or the examples and run it again. -->

# Objects and their properties

What tweens, keyframes, sets and presets can change. A value stays after its clip has ended.

## All objects

| Property | Value | Default | Meaning |
| --- | --- | --- | --- |
| `position` | vec2 | `[0, 0]` | Where the object's pivot is, in the space of its stage or parent. In world units. |
| `position.x` | number | `0` | The first number of "position". A clip on it conflicts with one on "position". In world units. |
| `position.y` | number | `0` | The second number of "position". Down is positive. In world units. |
| `rotation` | angle | `0` | Clockwise turn around the pivot. In degrees. |
| `scale` | vec2 | `[1, 1]` | Size as a factor, across and down. |
| `opacity` | number, 0 to 1 | `1` | 0 is invisible, 1 is solid. Children fade with their parent. |
| `visible` | boolean | `true` | Whether the object is drawn at all. |

## `sprite`

A picture from the asset library. The project must pin the asset under "assets".

| Property | Value | Default | Meaning |
| --- | --- | --- | --- |
| `tint` | color |  | Multiplies the colours of the picture. |
| `frame` | number, 0 to any | `0` | Which picture of a sprite sheet is shown, from 0. |

```json
{"asset": "prop.memory_chip", "id": "my_sprite", "stages": ["concept"], "transform": {"position": [960, 540]}, "type": "sprite"}
```

## `shape`

A rect, ellipse, line, polyline or SVG path. Which properties it has depends on the kind.

| Property | Value | Default | Meaning |
| --- | --- | --- | --- |
| `fill` | color |  | Colour of the inside. Without fill and stroke, a shape gets the theme's panel colour. |
| `stroke` | color |  | Colour of the outline. On a text it is an edge behind the letters, which keeps captions readable on any picture. |
| `stroke_width` | number, 0 to 200 |  | Width of the outline: 2 unless given, and 4 for lines and polylines. Half of a text's edge is hidden behind the letters. In world units. |
| `size` | vec2, 0 to any |  | Width and height of a rect or ellipse. Of a text, the height of its letters; the default comes from its style. In world units. |
| `corner_radius` | number, 0 to 2000 | `0` | Roundness of a rect. In world units. |
| `points` | points |  | Corners of a line or polyline, or the six control points of a tentacle from root to tip. The number of points cannot change. |
| `trim_start` | number, 0 to 1 | `0` | Where along the outline drawing starts, from 0 to 1. |
| `trim_end` | number, 0 to 1 | `1` | Where along the outline drawing ends. Animate it from 0 to 1 to draw a line. |

```json
{
  "corner_radius": 24,
  "fill": "#1A222D",
  "id": "my_shape",
  "shape": "rect",
  "size": [
    320,
    180
  ],
  "stages": [
    "concept"
  ],
  "stroke": "#5CC8FF",
  "transform": {
    "position": [
      960,
      540
    ]
  },
  "type": "shape"
}
```

## `text`

Words in one of the text styles.

| Property | Value | Default | Meaning |
| --- | --- | --- | --- |
| `text` | string |  | The words. |
| `color` | color |  | Colour of the letters. The default comes from the style. |
| `size` | number, 4 to 400 |  | Width and height of a rect or ellipse. Of a text, the height of its letters; the default comes from its style. In world units. |
| `reveal` | number, 0 to 1 | `1` | Share of the letters that are shown. Animate it from 0 to 1 to type a text. |
| `stroke` | color |  | Colour of the outline. On a text it is an edge behind the letters, which keeps captions readable on any picture. |
| `stroke_width` | number, 0 to 200 |  | Width of the outline: 2 unless given, and 4 for lines and polylines. Half of a text's edge is hidden behind the letters. In world units. |

```json
{"id": "my_text", "stages": ["concept"], "style": "title", "text": "Hello", "transform": {"position": [960, 540]}, "type": "text"}
```

## `group`

Draws nothing itself. Objects with it as "parent" move, turn and fade with it.

```json
{"id": "my_group", "stages": ["concept"], "transform": {"position": [960, 540]}, "type": "group"}
```

## `character`

Balthazar or the octopus. See "characters" for more properties, and "actions" for what they can do.

### balthazar

| Property | Value | Default | Meaning |
| --- | --- | --- | --- |
| `facing` | `"left"`, `"right"` |  | The way the character looks. Travelling sets it. Balthazar starts "right", the octopus "left". |
| `face.expression` | `"neutral"`, `"confused"`, `"worried"`, `"excited"`, `"angry"`, `"surprised"`, `"exhausted"`, `"smug"`, `"panicked"` | `"neutral"` | The whole face at once. It sets eyes and mouth unless they have clips of their own. |
| `face.intensity` | number, 0 to 1 | `1` | How strong the expression is. |
| `eyes.shape` | `"round"`, `"wide"`, `"narrow"`, `"half"`, `"happy"`, `"angry"`, `"sad"`, `"doubtful"` |  | Shape of the eyelids. Follows the expression unless set. |
| `eyes.direction` | vec2, -1 to 1 | `[0, 0]` | Where the pupils look: right and down are positive. |
| `eyes.open` | number, 0 to 1.5 |  | 0 is closed, 1 normal, 1.5 wide open. Follows the expression and blinking unless set. |
| `mouth.shape` | `"closed"`, `"small"`, `"open"`, `"wide"`, `"round"`, `"teeth_lip"`, `"tongue"`, `"rest"`, `"smile"`, `"grin"`, `"frown"`, `"smirk"`, `"gasp"`, `"grimace"`, `"wavy"` |  | Shape of the mouth. Follows speech and the expression unless set. |
| `mouth.open` | number, 0 to 1 |  | How far the mouth is open. Follows speech unless set. |

Its parts have one property, `rotation`, and are written like `balthazar#pelvis`: `pelvis`, `stool`, `thigh_left`, `shin_left`, `foot_left`, `sole_left`, `thigh_right`, `shin_right`, `foot_right`, `sole_right`, `torso`, `shirt`, `seam`, `button_1`, `button_2`, `button_3`, `pocket`, `pocket_card`, `neck`, `upper_arm_left`, `forearm_left`, `hand_left`, `knuckles_left`, `finger_left`, `watch`, `watch_face`, `head`, `hair_back`, `ear`, `stubble`, `bag_left`, `bag_line_left`, `bag_right`, `bag_line_right`, `nose`, `hair_front`, `hair_shine`, `pencil`, `pencil_tip`, `pencil_rubber`, `upper_arm_right`, `forearm_right`, `hand_right`, `knuckles_right`, `finger_right`, `mug_handle`, `mug`, `mug_text`.

### octopus

| Property | Value | Default | Meaning |
| --- | --- | --- | --- |
| `facing` | `"left"`, `"right"` |  | The way the character looks. Travelling sets it. Balthazar starts "right", the octopus "left". |
| `face.expression` | `"neutral"`, `"happy"`, `"excited"`, `"smug"`, `"annoyed"`, `"confused"`, `"focused"`, `"shocked"`, `"satisfied"` | `"neutral"` | The whole face at once. It sets eyes and mouth unless they have clips of their own. |
| `face.intensity` | number, 0 to 1 | `1` | How strong the expression is. |
| `eyes.shape` | `"round"`, `"wide"`, `"narrow"`, `"half"`, `"happy"`, `"angry"`, `"sad"`, `"doubtful"` |  | Shape of the eyelids. Follows the expression unless set. |
| `eyes.direction` | vec2, -1 to 1 | `[0, 0]` | Where the pupils look: right and down are positive. |
| `eyes.open` | number, 0 to 1.5 |  | 0 is closed, 1 normal, 1.5 wide open. Follows the expression and blinking unless set. |
| `mouth.shape` | `"closed"`, `"small"`, `"open"`, `"wide"`, `"round"`, `"teeth_lip"`, `"tongue"`, `"rest"`, `"smile"`, `"grin"`, `"frown"`, `"smirk"`, `"gasp"`, `"grimace"`, `"wavy"` |  | Shape of the mouth. Follows speech and the expression unless set. |
| `mouth.open` | number, 0 to 1 |  | How far the mouth is open. Follows speech unless set. |
| `mood.color` | color |  | The octopus's colour. The action set_mood changes it to one of the four that have a meaning. |
| `tentacle_1.root` | vec2 |  | The place on the body where the tentacle starts. In world units. |
| `tentacle_1.points` | points |  | The tentacle's six control points, from root to tip. In world units. |
| `tentacle_2.root` | vec2 |  | The place on the body where the tentacle starts. In world units. |
| `tentacle_2.points` | points |  | The tentacle's six control points, from root to tip. In world units. |
| `tentacle_3.root` | vec2 |  | The place on the body where the tentacle starts. In world units. |
| `tentacle_3.points` | points |  | The tentacle's six control points, from root to tip. In world units. |
| `tentacle_4.root` | vec2 |  | The place on the body where the tentacle starts. In world units. |
| `tentacle_4.points` | points |  | The tentacle's six control points, from root to tip. In world units. |
| `tentacle_5.root` | vec2 |  | The place on the body where the tentacle starts. In world units. |
| `tentacle_5.points` | points |  | The tentacle's six control points, from root to tip. In world units. |
| `tentacle_6.root` | vec2 |  | The place on the body where the tentacle starts. In world units. |
| `tentacle_6.points` | points |  | The tentacle's six control points, from root to tip. In world units. |
| `tentacle_7.root` | vec2 |  | The place on the body where the tentacle starts. In world units. |
| `tentacle_7.points` | points |  | The tentacle's six control points, from root to tip. In world units. |
| `tentacle_8.root` | vec2 |  | The place on the body where the tentacle starts. In world units. |
| `tentacle_8.points` | points |  | The tentacle's six control points, from root to tip. In world units. |

Its parts have one property, `rotation`, and are written like `octopus#body`: `body`, `shine`, `moustache`, `hat`, `hat_band`, `hat_brim`, `hat_shine`, `bow_left`, `bow_right`, `bow_knot`.

```json
{"character": "octopus", "id": "my_character", "mood": "purple", "stages": ["concept"], "transform": {"position": [960, 540]}, "type": "character"}
```

## `component`

A technical visual, such as code, a diagram or memory. See "components".

```json
{
  "component": "diagram.box",
  "id": "my_component",
  "props": {
    "label": "Server"
  },
  "stages": [
    "concept"
  ],
  "transform": {
    "position": [
      960,
      540
    ]
  },
  "type": "component"
}
```

## `camera`

Not an object of the project: every project has it, as the target "camera".

| Property | Value | Default | Meaning |
| --- | --- | --- | --- |
| `center` | vec2 |  | What the middle of the picture shows. Starts from the shot's preset. In world units. |
| `zoom` | number, 1 to 8 |  | 1 shows the whole canvas, 2 half of it. Starts from the shot's preset. |
| `rotation` | angle | `0` | Tilts the picture. In degrees. |

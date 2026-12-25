<!-- Written by tools/gen_docs.py. Do not edit: change the engine or the examples and run it again. -->

# Effects, transitions, easing and styles

## Effects

Clips of the type `effect`.

### `particles_pop`

Dots fly out from the target and shrink. It needs a target.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `color` | string | `"#5CC8FF"` | Colour of the effect, #RRGGBB. |
| `count` | number, 1 to 200 | `24` | How many. |
| `size` | number, 1 to 200 | `16` | Size of a dot, or width of a line. In world units. |
| `spread` | number, 1 to 2000 | `260` | How far they fly. In world units. |

```json
{
  "duration_ms": 1000,
  "effect": "particles_pop",
  "id": "my_particles_pop",
  "params": {
    "color": "#EDB93A",
    "count": 32
  },
  "start_ms": 0,
  "target": "octopus",
  "type": "effect"
}
```

### `glow_pulse`

A soft light swells around the target and fades again. It needs a target.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `color` | string | `"#5CC8FF"` | Colour of the effect, #RRGGBB. |
| `pulses` | number, 1 to 100 | `1` | How often it swells during the clip. |
| `radius` | number, 1 to 2000 | `260` | Radius of the light or the glass. In world units. |
| `strength` | number, 0 to 1 | `0.6` | 0 is nothing, 1 is all. |

```json
{"duration_ms": 1000, "effect": "glow_pulse", "id": "my_glow_pulse", "params": {"pulses": 2}, "start_ms": 0, "target": "octopus", "type": "effect"}
```

### `spotlight`

Darkens everything except a circle around the target. It needs a target.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `radius` | number, 1 to 2000 | `260` | Radius of the light or the glass. In world units. |
| `strength` | number, 0 to 1 | `0.6` | 0 is nothing, 1 is all. |

```json
{"duration_ms": 1000, "effect": "spotlight", "id": "my_spotlight", "params": {"radius": 320}, "start_ms": 0, "target": "octopus", "type": "effect"}
```

### `vignette`

Darkens the edges of the picture. It has no target.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `strength` | number, 0 to 1 | `0.6` | 0 is nothing, 1 is all. |

```json
{"duration_ms": 1000, "effect": "vignette", "id": "my_vignette", "params": {"strength": 0.5}, "start_ms": 0, "type": "effect"}
```

### `grey_world`

Takes the colours out of the picture, except those of the target, if there is one, and the hues in "keep". The layer "overlay" stays as it is.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `keep` | list of string | `[]` | Colours whose hue stays. |
| `strength` | number, 0 to 1 | `1` | 0 is nothing, 1 is all. |
| `tolerance` | number, 0 to 180 | `10` | How far a hue may be from one in "keep". In degrees. |

```json
{"duration_ms": 1000, "effect": "grey_world", "id": "my_grey_world", "params": {"keep": ["#EDB93A"]}, "start_ms": 0, "type": "effect"}
```

### `speed_lines`

Comic lines that point at the target, or at the middle of the picture without one.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `color` | string | `"#FFFFFF"` | Colour of the effect, #RRGGBB. |
| `count` | number, 8 to 200 | `60` | How many. |
| `radius` | number, 0 to 2000 | `420` | How much of the middle stays free. In world units. |
| `size` | number, 1 to 200 | `18` | Size of a dot, or width of a line. In world units. |
| `strength` | number, 0 to 1 | `0.6` | 0 is nothing, 1 is all. |

```json
{"duration_ms": 1000, "effect": "speed_lines", "id": "my_speed_lines", "params": {"count": 80}, "start_ms": 0, "type": "effect"}
```

### `magnifier`

A round glass that shows the target larger, over it or at "position" on the picture. It needs a target.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `color` | string | `"#5CC8FF"` | Colour of the effect, #RRGGBB. |
| `position` | [x, y] |  | Middle of the glass on the picture, [x, y]. Without it, the glass lies over its target. |
| `radius` | number, 20 to 1000 | `260` | Radius of the light or the glass. In world units. |
| `zoom` | number, 1 to 8 | `2` | How much larger the glass shows things. |

```json
{
  "duration_ms": 1000,
  "effect": "magnifier",
  "id": "my_magnifier",
  "params": {
    "position": [
      1500,
      300
    ],
    "zoom": 2.5
  },
  "start_ms": 0,
  "target": "octopus",
  "type": "effect"
}
```

## Transitions

| ID | Meaning |
| --- | --- |
| `cut` | The new shot is simply there. Its duration_ms is 0. |
| `dissolve` | The new shot fades in over the old one. |
| `fade_black` | Down to black and up again. |
| `wipe_left` | An edge moves to the left and uncovers the new shot. |
| `wipe_right` | An edge moves to the right and uncovers the new shot. |
| `zoom_through` | Flies into the old shot and out into the new one. |

## Easing

| ID | Meaning |
| --- | --- |
| `linear` | Constant speed. |
| `ease_in` | Starts slowly. |
| `ease_out` | Ends slowly. Good for things that arrive. |
| `ease_in_out` | Starts and ends slowly. Good for moves from place to place. |
| `smooth_step` | A gentler ease_in_out. |
| `step` | Stays at the first value and jumps at the end. |
| `cubic_bezier` | A curve of your own, written {"cubic_bezier": [x1, y1, x2, y2]} as in CSS. x from 0 to 1, y from -10 to 10, so it can overshoot. |

## Interpolation

| ID | Meaning |
| --- | --- |
| `auto` | The default: linear for numbers and points, oklab for colours, discrete for names, text, yes or no, and sprite frames. |
| `linear` | Mixes numbers evenly. Angles too, so 0 to 720 turns twice. On "frame" it plays the frames in between. |
| `oklab` | Mixes colours the way eyes see them. |
| `discrete` | Jumps to the new value at the start of the clip or at each key. |
| `shortest_angle` | Turns the short way round. |

## Text styles

| ID | Meaning |
| --- | --- |
| `body` | Font inter_regular, size 44, colour #E6EDF3 |
| `caption` | Font inter_regular, size 28, colour #8B9BAB |
| `code` | Font mono_regular, size 44, colour #E6EDF3 |
| `heading` | Font inter_semibold, size 60, colour #E6EDF3 |
| `label` | Font inter_semibold, size 34, colour #E6EDF3 |
| `title` | Font inter_bold, size 88, colour #E6EDF3 |

## Export profiles

| ID | Size | Meaning |
| --- | --- | --- |
| `draft` | 640 x 360 | A third of the size, for a quick look at the timing. Width and height change places for a vertical project. |
| `preview` | 960 x 540 | Half the size, for checking before the final video. Width and height change places for a vertical project. |
| `final` | 1920 x 1080 | The finished video. H.264 High, AAC sound. Width and height change places for a vertical project. |

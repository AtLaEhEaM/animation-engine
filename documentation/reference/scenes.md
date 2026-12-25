<!-- Written by tools/gen_docs.py. Do not edit: change the engine or the examples and run it again. -->

# Environments

Positions are in world units, which are pixels of the canvas. The origin is top left and y goes down. A box is x, y, width, height. Content on a monitor has the slot, such as `main_monitor#screen`, as its `parent` and coordinates of its own from the top left of the screen.

## `concept_stage`

Concept stage. Layers from back to front: `background`, `wall`, `screens`, `characters_back`, `desk`, `characters_front`, `foreground`, `fx`, `overlay`.

### concept_stage, landscape, 1920 x 1080

| Mark | Position |
| --- | --- |
| `center` | `[960, 540]` |
| `center_front` | `[960, 1040]` |
| `content_left` | `[640, 540]` |
| `content_right` | `[1280, 540]` |
| `left_default` | `[250, 1010]` |
| `left_near_monitor` | `[420, 1010]` |
| `left_offscreen` | `[-260, 1010]` |
| `left_presenter` | `[250, 1010]` |
| `right_default` | `[1640, 620]` |
| `right_near_monitor` | `[1520, 470]` |
| `right_offscreen` | `[2180, 1010]` |
| `right_offscreen_float` | `[2180, 620]` |
| `right_presenter` | `[1660, 640]` |

| Camera preset | Centre | Zoom |
| --- | --- | --- |
| `concept_stage` | `[960, 540]` | 1 |
| `character_closeup` | the subject's `head` | 2 |

| Object | Layer | Box | Slot and its size |
| --- | --- | --- | --- |
| `stage_background` | `background` | `[-96, -54, 2112, 1188]` |  |

### concept_stage, portrait, 1080 x 1920

| Mark | Position |
| --- | --- |
| `center` | `[540, 960]` |
| `center_front` | `[540, 1760]` |
| `content_left` | `[540, 600]` |
| `content_right` | `[540, 1200]` |
| `left_default` | `[290, 1700]` |
| `left_near_monitor` | `[400, 1660]` |
| `left_offscreen` | `[-260, 1700]` |
| `left_presenter` | `[280, 1760]` |
| `right_default` | `[790, 1260]` |
| `right_near_monitor` | `[800, 1060]` |
| `right_offscreen` | `[1340, 1700]` |
| `right_offscreen_float` | `[1340, 1260]` |
| `right_presenter` | `[790, 1420]` |

| Camera preset | Centre | Zoom |
| --- | --- | --- |
| `concept_stage` | `[540, 960]` | 1 |
| `character_closeup` | the subject's `head` | 1.7 |

| Object | Layer | Box | Slot and its size |
| --- | --- | --- | --- |
| `stage_background` | `background` | `[-54, -96, 1188, 2112]` |  |

## `floating_object_demo`

Floating object demo. Layers from back to front: `background`, `wall`, `screens`, `characters_back`, `desk`, `characters_front`, `foreground`, `fx`, `overlay`.

### floating_object_demo, landscape, 1920 x 1080

| Mark | Position |
| --- | --- |
| `center` | `[960, 540]` |
| `content_left` | `[640, 540]` |
| `content_right` | `[1280, 540]` |
| `left_presenter` | `[250, 1010]` |
| `right_presenter` | `[1660, 640]` |

| Camera preset | Centre | Zoom |
| --- | --- | --- |
| `floating_object_demo` | `[960, 540]` | 1 |

| Object | Layer | Box | Slot and its size |
| --- | --- | --- | --- |
| `stage_background` | `background` | `[-96, -54, 2112, 1188]` |  |

### floating_object_demo, portrait, 1080 x 1920

| Mark | Position |
| --- | --- |
| `center` | `[540, 960]` |
| `content_left` | `[540, 600]` |
| `content_right` | `[540, 1200]` |
| `left_presenter` | `[280, 1760]` |
| `right_presenter` | `[790, 1420]` |

| Camera preset | Centre | Zoom |
| --- | --- | --- |
| `floating_object_demo` | `[540, 960]` | 1 |

| Object | Layer | Box | Slot and its size |
| --- | --- | --- | --- |
| `stage_background` | `background` | `[-54, -96, 1188, 2112]` |  |

## `technical_studio`

The Technical Studio. Layers from back to front: `background`, `wall`, `screens`, `characters_back`, `desk`, `characters_front`, `foreground`, `fx`, `overlay`.

### technical_studio, landscape, 1920 x 1080

| Mark | Position |
| --- | --- |
| `center_front` | `[960, 1040]` |
| `left_default` | `[250, 1010]` |
| `left_near_monitor` | `[420, 1010]` |
| `left_offscreen` | `[-260, 1010]` |
| `right_default` | `[1640, 620]` |
| `right_near_monitor` | `[1520, 470]` |
| `right_offscreen` | `[2180, 1010]` |
| `right_offscreen_float` | `[2180, 620]` |

| Camera preset | Centre | Zoom |
| --- | --- | --- |
| `studio_wide` | `[960, 540]` | 1 |
| `studio_medium` | `[960, 575]` | 1.12 |
| `character_closeup` | the subject's `head` | 2 |
| `monitor_closeup` | `[960, 390]` | 1.9 |

| Object | Layer | Box | Slot and its size |
| --- | --- | --- | --- |
| `wall_back` | `background` | `[-96, -54, 2112, 1004]` |  |
| `floor` | `background` | `[-96, 950, 2112, 184]` |  |
| `acoustic_panels` | `wall` | `[-60, 20, 520, 110]` |  |
| `shelf_left` | `wall` | `[40, 440, 150, 24]` |  |
| `shelf_right` | `wall` | `[1730, 440, 150, 24]` |  |
| `main_monitor` | `screens` | `[480, 120, 960, 540]` | `main_monitor#screen` `[1600, 900]` |
| `left_monitor` | `screens` | `[110, 150, 300, 169]` | `left_monitor#screen` `[800, 450]` |
| `right_monitor` | `screens` | `[1510, 150, 300, 169]` | `right_monitor#screen` `[800, 450]` |
| `desk` | `desk` | `[440, 800, 1040, 200]` |  |
| `keyboard` | `desk` | `[820, 782, 280, 24]` |  |
| `mouse` | `desk` | `[1130, 784, 44, 22]` |  |
| `coffee_cup` | `desk` | `[1300, 740, 48, 62]` |  |

### technical_studio, portrait, 1080 x 1920

| Mark | Position |
| --- | --- |
| `center_front` | `[540, 1760]` |
| `left_default` | `[290, 1700]` |
| `left_near_monitor` | `[400, 1660]` |
| `left_offscreen` | `[-260, 1700]` |
| `right_default` | `[790, 1260]` |
| `right_near_monitor` | `[800, 1060]` |
| `right_offscreen` | `[1340, 1700]` |
| `right_offscreen_float` | `[1340, 1260]` |

| Camera preset | Centre | Zoom |
| --- | --- | --- |
| `studio_wide` | `[540, 960]` | 1 |
| `studio_medium` | `[540, 1010]` | 1.12 |
| `character_closeup` | the subject's `head` | 1.7 |
| `monitor_closeup` | `[540, 630]` | 1.12 |

| Object | Layer | Box | Slot and its size |
| --- | --- | --- | --- |
| `wall_back` | `background` | `[-54, -96, 1188, 1646]` |  |
| `floor` | `background` | `[-54, 1550, 1188, 466]` |  |
| `acoustic_panels` | `wall` | `[-40, 20, 420, 60]` |  |
| `shelf_left` | `wall` | `[60, 960, 190, 24]` |  |
| `shelf_right` | `wall` | `[850, 960, 170, 24]` |  |
| `main_monitor` | `screens` | `[60, 360, 960, 540]` | `main_monitor#screen` `[1600, 900]` |
| `left_monitor` | `screens` | `[80, 120, 300, 169]` | `left_monitor#screen` `[800, 450]` |
| `right_monitor` | `screens` | `[700, 120, 300, 169]` | `right_monitor#screen` `[800, 450]` |
| `desk` | `desk` | `[390, 1380, 640, 220]` |  |
| `keyboard` | `desk` | `[560, 1362, 220, 24]` |  |
| `mouse` | `desk` | `[800, 1364, 44, 22]` |  |
| `coffee_cup` | `desk` | `[920, 1320, 48, 62]` |  |

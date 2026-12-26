<!-- Written by tools/gen_docs.py. Do not edit: change the engine or the examples and run it again. -->

# Environments

Positions are in world units, which are pixels of the canvas. The origin is top left and y goes down. A box is x, y, width, height. Content on a monitor has the slot, such as `main_monitor#screen`, as its `parent` and coordinates of its own from the top left of the screen.

## `city_night`

Roof over the city at night. Layers from back to front: `background`, `wall`, `screens`, `characters_back`, `desk`, `characters_front`, `foreground`, `fx`, `overlay`.

### city_night, landscape, 1920 x 1080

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
| `city_sky` | `background` | `[-616, -54, 3152, 1188]` |  |
| `city_stars_1` | `background` | `[-96, -54, 2112, 1188]` |  |
| `city_stars_2` | `background` | `[-96, -54, 2112, 1188]` |  |
| `city_moon` | `background` | `[-96, -54, 2112, 1188]` |  |
| `city_clouds` | `background` | `[-96, -54, 2112, 1188]` |  |
| `city_far` | `background` | `[-96, -54, 2112, 1188]` |  |
| `city_haze` | `background` | `[-96, -54, 2112, 1188]` |  |
| `city_mid` | `background` | `[-96, -54, 2112, 1188]` |  |
| `city_veil` | `background` | `[-96, -54, 2112, 1188]` |  |
| `city_roof` | `background` | `[-96, -54, 2112, 1188]` |  |
| `city_billboard` | `wall` | `[-96, -54, 2112, 1188]` |  |
| `city_tank` | `desk` | `[-96, -54, 2112, 1188]` |  |
| `city_near` | `foreground` | `[-96, -54, 2112, 1188]` |  |
| `main_monitor` | `screens` | `[480, 120, 960, 540]` | `main_monitor#screen` `[1600, 900]` |

### city_night, portrait, 1080 x 1920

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
| `city_sky` | `background` | `[-574, -96, 2228, 2112]` |  |
| `city_stars_1` | `background` | `[-54, -96, 1188, 2112]` |  |
| `city_stars_2` | `background` | `[-54, -96, 1188, 2112]` |  |
| `city_moon` | `background` | `[-54, -96, 1188, 2112]` |  |
| `city_clouds` | `background` | `[-54, -96, 1188, 2112]` |  |
| `city_far` | `background` | `[-54, -96, 1188, 2112]` |  |
| `city_haze` | `background` | `[-54, -96, 1188, 2112]` |  |
| `city_mid` | `background` | `[-54, -96, 1188, 2112]` |  |
| `city_veil` | `background` | `[-54, -96, 1188, 2112]` |  |
| `city_roof` | `background` | `[-54, -96, 1188, 2112]` |  |
| `city_billboard` | `wall` | `[-54, -96, 1188, 2112]` |  |
| `city_tank` | `desk` | `[-54, -96, 1188, 2112]` |  |
| `city_near` | `foreground` | `[-54, -96, 1188, 2112]` |  |
| `main_monitor` | `screens` | `[60, 360, 960, 540]` | `main_monitor#screen` `[1600, 900]` |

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

## `diner`

Diner kitchen. Layers from back to front: `background`, `wall`, `screens`, `characters_back`, `desk`, `characters_front`, `foreground`, `fx`, `overlay`.

### diner, landscape, 1920 x 1080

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
| `diner_street` | `background` | `[-616, -54, 3152, 1188]` |  |
| `diner_houses` | `background` | `[-96, -54, 2112, 1188]` |  |
| `diner_cars` | `background` | `[-96, -54, 2112, 1188]` |  |
| `diner_wall` | `background` | `[-96, -54, 2112, 1188]` |  |
| `diner_shelf` | `background` | `[-96, -54, 2112, 1188]` |  |
| `diner_floor` | `background` | `[-96, -54, 2112, 1188]` |  |
| `diner_menu` | `wall` | `[-96, -54, 2112, 1188]` |  |
| `diner_bulbs_1` | `wall` | `[-96, -54, 2112, 1188]` |  |
| `diner_bulbs_2` | `wall` | `[-96, -54, 2112, 1188]` |  |
| `diner_counter` | `desk` | `[-96, -54, 2112, 1188]` |  |
| `diner_lamps` | `background` | `[-96, -54, 2112, 1188]` |  |
| `diner_near` | `foreground` | `[-96, -54, 2112, 1188]` |  |
| `main_monitor` | `screens` | `[480, 120, 960, 540]` | `main_monitor#screen` `[1600, 900]` |

### diner, portrait, 1080 x 1920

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
| `diner_street` | `background` | `[-574, -96, 2228, 2112]` |  |
| `diner_houses` | `background` | `[-54, -96, 1188, 2112]` |  |
| `diner_cars` | `background` | `[-54, -96, 1188, 2112]` |  |
| `diner_wall` | `background` | `[-54, -96, 1188, 2112]` |  |
| `diner_shelf` | `background` | `[-54, -96, 1188, 2112]` |  |
| `diner_floor` | `background` | `[-54, -96, 1188, 2112]` |  |
| `diner_menu` | `wall` | `[-54, -96, 1188, 2112]` |  |
| `diner_bulbs_1` | `wall` | `[-54, -96, 1188, 2112]` |  |
| `diner_bulbs_2` | `wall` | `[-54, -96, 1188, 2112]` |  |
| `diner_counter` | `desk` | `[-54, -96, 1188, 2112]` |  |
| `diner_lamps` | `background` | `[-54, -96, 1188, 2112]` |  |
| `diner_near` | `foreground` | `[-54, -96, 1188, 2112]` |  |
| `main_monitor` | `screens` | `[60, 360, 960, 540]` | `main_monitor#screen` `[1600, 900]` |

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

## `inside_computer`

Inside a computer. Layers from back to front: `background`, `wall`, `screens`, `characters_back`, `desk`, `characters_front`, `foreground`, `fx`, `overlay`.

### inside_computer, landscape, 1920 x 1080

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
| `chips_case` | `background` | `[-616, -54, 3152, 1188]` |  |
| `chips_traces` | `background` | `[-96, -54, 2112, 1188]` |  |
| `chips_far` | `background` | `[-96, -54, 2112, 1188]` |  |
| `chips_haze` | `background` | `[-96, -54, 2112, 1188]` |  |
| `chips_mid` | `background` | `[-96, -54, 2112, 1188]` |  |
| `chips_fan_frame` | `background` | `[-96, -54, 2112, 1188]` |  |
| `chips_fan` | `background` | `[-76, 66, 260, 260]` |  |
| `chips_floor` | `background` | `[-96, -54, 2112, 1188]` |  |
| `chips_pulse_1` | `background` | `[-96, -54, 2112, 1188]` |  |
| `chips_pulse_2` | `background` | `[-96, -54, 2112, 1188]` |  |
| `chips_stand` | `wall` | `[-96, -54, 2112, 1188]` |  |
| `chips_cpu` | `desk` | `[-96, -54, 2112, 1188]` |  |
| `chips_near` | `foreground` | `[-96, -54, 2112, 1188]` |  |
| `main_monitor` | `screens` | `[480, 120, 960, 540]` | `main_monitor#screen` `[1600, 900]` |

### inside_computer, portrait, 1080 x 1920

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
| `chips_case` | `background` | `[-574, -96, 2228, 2112]` |  |
| `chips_traces` | `background` | `[-54, -96, 1188, 2112]` |  |
| `chips_far` | `background` | `[-54, -96, 1188, 2112]` |  |
| `chips_haze` | `background` | `[-54, -96, 1188, 2112]` |  |
| `chips_mid` | `background` | `[-54, -96, 1188, 2112]` |  |
| `chips_fan_frame` | `background` | `[-54, -96, 1188, 2112]` |  |
| `chips_fan` | `background` | `[410, 4, 260, 260]` |  |
| `chips_floor` | `background` | `[-54, -96, 1188, 2112]` |  |
| `chips_pulse_1` | `background` | `[-54, -96, 1188, 2112]` |  |
| `chips_pulse_2` | `background` | `[-54, -96, 1188, 2112]` |  |
| `chips_stand` | `wall` | `[-54, -96, 1188, 2112]` |  |
| `chips_cpu` | `desk` | `[-54, -96, 1188, 2112]` |  |
| `chips_near` | `foreground` | `[-54, -96, 1188, 2112]` |  |
| `main_monitor` | `screens` | `[60, 360, 960, 540]` | `main_monitor#screen` `[1600, 900]` |

## `library`

Library. Layers from back to front: `background`, `wall`, `screens`, `characters_back`, `desk`, `characters_front`, `foreground`, `fx`, `overlay`.

### library, landscape, 1920 x 1080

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
| `library_hall` | `background` | `[-616, -54, 3152, 1188]` |  |
| `library_arches` | `background` | `[-96, -54, 2112, 1188]` |  |
| `library_beams` | `background` | `[-96, -54, 2112, 1188]` |  |
| `library_back` | `background` | `[-96, -54, 2112, 1188]` |  |
| `library_shelves` | `background` | `[-96, -54, 2112, 1188]` |  |
| `library_ladder` | `background` | `[-96, -54, 2112, 1188]` |  |
| `library_veil` | `background` | `[-96, -54, 2112, 1188]` |  |
| `library_floor` | `background` | `[-96, -54, 2112, 1188]` |  |
| `library_frame` | `wall` | `[-96, -54, 2112, 1188]` |  |
| `library_table` | `desk` | `[-96, -54, 2112, 1188]` |  |
| `library_lamps` | `background` | `[-96, -54, 2112, 1188]` |  |
| `library_near` | `foreground` | `[-96, -54, 2112, 1188]` |  |
| `main_monitor` | `screens` | `[480, 120, 960, 540]` | `main_monitor#screen` `[1600, 900]` |

### library, portrait, 1080 x 1920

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
| `library_hall` | `background` | `[-574, -96, 2228, 2112]` |  |
| `library_arches` | `background` | `[-54, -96, 1188, 2112]` |  |
| `library_beams` | `background` | `[-54, -96, 1188, 2112]` |  |
| `library_back` | `background` | `[-54, -96, 1188, 2112]` |  |
| `library_shelves` | `background` | `[-54, -96, 1188, 2112]` |  |
| `library_ladder` | `background` | `[-54, -96, 1188, 2112]` |  |
| `library_veil` | `background` | `[-54, -96, 1188, 2112]` |  |
| `library_floor` | `background` | `[-54, -96, 1188, 2112]` |  |
| `library_frame` | `wall` | `[-54, -96, 1188, 2112]` |  |
| `library_table` | `desk` | `[-54, -96, 1188, 2112]` |  |
| `library_lamps` | `background` | `[-54, -96, 1188, 2112]` |  |
| `library_near` | `foreground` | `[-54, -96, 1188, 2112]` |  |
| `main_monitor` | `screens` | `[60, 360, 960, 540]` | `main_monitor#screen` `[1600, 900]` |

## `loft`

The studio with windows. Layers from back to front: `background`, `wall`, `screens`, `characters_back`, `desk`, `characters_front`, `foreground`, `fx`, `overlay`.

### loft, landscape, 1920 x 1080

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
| `loft_sky` | `background` | `[-616, -54, 3152, 1188]` |  |
| `loft_clouds` | `background` | `[-96, -54, 2112, 1188]` |  |
| `loft_town` | `background` | `[-96, -54, 2112, 1188]` |  |
| `loft_trees` | `background` | `[-96, -54, 2112, 1188]` |  |
| `loft_wall` | `background` | `[-96, -54, 2112, 1188]` |  |
| `loft_things` | `background` | `[-96, -54, 2112, 1188]` |  |
| `loft_floor` | `background` | `[-96, -54, 2112, 1188]` |  |
| `loft_desk` | `desk` | `[-96, -54, 2112, 1188]` |  |
| `loft_near` | `foreground` | `[-96, -54, 2112, 1188]` |  |
| `main_monitor` | `screens` | `[480, 120, 960, 540]` | `main_monitor#screen` `[1600, 900]` |

### loft, portrait, 1080 x 1920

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
| `loft_sky` | `background` | `[-574, -96, 2228, 2112]` |  |
| `loft_clouds` | `background` | `[-54, -96, 1188, 2112]` |  |
| `loft_town` | `background` | `[-54, -96, 1188, 2112]` |  |
| `loft_trees` | `background` | `[-54, -96, 1188, 2112]` |  |
| `loft_wall` | `background` | `[-54, -96, 1188, 2112]` |  |
| `loft_things` | `background` | `[-54, -96, 1188, 2112]` |  |
| `loft_floor` | `background` | `[-54, -96, 1188, 2112]` |  |
| `loft_desk` | `desk` | `[-54, -96, 1188, 2112]` |  |
| `loft_near` | `foreground` | `[-54, -96, 1188, 2112]` |  |
| `main_monitor` | `screens` | `[60, 360, 960, 540]` | `main_monitor#screen` `[1600, 900]` |

## `server_room`

Server room. Layers from back to front: `background`, `wall`, `screens`, `characters_back`, `desk`, `characters_front`, `foreground`, `fx`, `overlay`.

### server_room, landscape, 1920 x 1080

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
| `servers_dark` | `background` | `[-616, -54, 3152, 1188]` |  |
| `servers_far` | `background` | `[-96, -54, 2112, 1188]` |  |
| `servers_far_lights_1` | `background` | `[-96, -54, 2112, 1188]` |  |
| `servers_far_lights_2` | `background` | `[-96, -54, 2112, 1188]` |  |
| `servers_haze` | `background` | `[-96, -54, 2112, 1188]` |  |
| `servers_racks` | `background` | `[-96, -54, 2112, 1188]` |  |
| `servers_lights_1` | `background` | `[-96, -54, 2112, 1188]` |  |
| `servers_lights_2` | `background` | `[-96, -54, 2112, 1188]` |  |
| `servers_lights_3` | `background` | `[-96, -54, 2112, 1188]` |  |
| `servers_veil` | `background` | `[-96, -54, 2112, 1188]` |  |
| `servers_floor` | `background` | `[-96, -54, 2112, 1188]` |  |
| `servers_pipes` | `background` | `[-96, -54, 2112, 1188]` |  |
| `servers_cart` | `desk` | `[-96, -54, 2112, 1188]` |  |
| `servers_near` | `foreground` | `[-96, -54, 2112, 1188]` |  |
| `main_monitor` | `screens` | `[480, 120, 960, 540]` | `main_monitor#screen` `[1600, 900]` |

### server_room, portrait, 1080 x 1920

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
| `servers_dark` | `background` | `[-574, -96, 2228, 2112]` |  |
| `servers_far` | `background` | `[-54, -96, 1188, 2112]` |  |
| `servers_far_lights_1` | `background` | `[-54, -96, 1188, 2112]` |  |
| `servers_far_lights_2` | `background` | `[-54, -96, 1188, 2112]` |  |
| `servers_haze` | `background` | `[-54, -96, 1188, 2112]` |  |
| `servers_racks` | `background` | `[-54, -96, 1188, 2112]` |  |
| `servers_lights_1` | `background` | `[-54, -96, 1188, 2112]` |  |
| `servers_lights_2` | `background` | `[-54, -96, 1188, 2112]` |  |
| `servers_lights_3` | `background` | `[-54, -96, 1188, 2112]` |  |
| `servers_veil` | `background` | `[-54, -96, 1188, 2112]` |  |
| `servers_floor` | `background` | `[-54, -96, 1188, 2112]` |  |
| `servers_pipes` | `background` | `[-54, -96, 1188, 2112]` |  |
| `servers_cart` | `desk` | `[-54, -96, 1188, 2112]` |  |
| `servers_near` | `foreground` | `[-54, -96, 1188, 2112]` |  |
| `main_monitor` | `screens` | `[60, 360, 960, 540]` | `main_monitor#screen` `[1600, 900]` |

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

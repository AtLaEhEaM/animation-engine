# Animation

A project has two files. `project.json` says what exists, `timeline/timeline.json` what happens. `animator schema export project` and `... timeline` give their exact shape.

## Objects

An [object](reference/properties.md) is a sprite, shape, text, group, character or component. It is on one or more `stages`, or has a `parent` and moves with it. A stage is a use of an [environment](reference/scenes.md), whose marks name useful positions. Coordinates are pixels of the canvas; y goes down.

Things are drawn by `layer`, then `z`, then ID. From back to front: `background`, `wall`, `screens`, `characters_back`, `desk`, `characters_front`, `foreground`, `fx`, `overlay`. The camera does not move `overlay`, which is for captions.

## Clips

| Type | Use |
|---|---|
| `tween` | One property from a value to another. Without `from`, it starts at what it is then. |
| `keyframes` | Several values, with an easing for each part |
| `set` | A change at once |
| `action` | What [characters, the camera](reference/actions.md) and [components](reference/components.md) can do |
| `preset` | A group of tweens that the project defines under `animation_presets` |
| `effect` | [Spotlight, particles, speed lines](reference/effects.md) and others |

A property keeps its value after a clip. Clips on the same property must not overlap, but may touch.

## Time

Times are whole milliseconds. Every item starts at `start_ms`, or at a `start_ref`: the start or end of another item, or of a word in a spoken line, plus `offset_ms`. With references, changing one line moves everything that belongs to it. `animator timeline resolve <project>` shows the results.

Music at 120 beats per minute has a beat every 500 ms. Cuts on the beat feel right, and a transition starts on the cut, not before it.

## Chunks and shots

Both cover the whole video without gaps. Shots are what the viewer sees: a stage, a [camera](camera.md) preset, a transition. Chunks are what the renderer keeps and repeats. They do not have to match, but it is easiest if a chunk ends at a cut.

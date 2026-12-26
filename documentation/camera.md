# Camera

A shot starts from a preset of its [environment](reference/scenes.md). `character_closeup` also needs a `subject`. All other camera work is an [action](reference/actions.md) with the target `camera`: `pan_to`, `zoom_to`, `focus`, `follow`, `shake`, `wobble`, `dramatic_zoom` and `reset`. It belongs to one shot and must end with it.

`focus` is the most useful one: it moves so that an object or a part of it, such as `code#line_4`, fills the picture.

The camera never shows what is beyond the room. If a move would, the engine zooms in or moves the centre just enough.

`transition_in` on a shot is one of the [transitions](reference/effects.md#transitions). It runs in the first moments of the new shot. Between shots of the same scene a plain cut is usually best.

A vertical project uses the vertical layout of each environment: the same names, other positions.

Recipe: [camera and transitions](cookbook/camera_transition.md).

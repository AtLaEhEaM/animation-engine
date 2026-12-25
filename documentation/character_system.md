# Characters

Balthazar and the octopus are drawn from shapes in `templates/characters`. In the timeline they are moved by [actions](reference/actions.md), not by single joints.

**Channels.** Each action uses some channels, such as `legs`, `arm_left` or `mouth`. Actions that share none can run together: walk, talk and look at something at once. If two need the same one, the project is refused with `E_CHANNEL_CONFLICT`. The arms in walking, shrugging and reacting only fill in, so pointing while walking works.

**Speaking** takes two things: a line under `audio.dialogue`, and the action `talk` with that line, starting with it and as long as it is. The mouth follows the sounds in the line's alignment. `explain` moves the octopus's tentacles to a line in the same way.

**Faces.** `express` changes the expression, and it stays until the next one. The octopus also has a mood, his colour: red for a warning, yellow for excitement, purple for explaining, green for approval. Expression and mood are separate.

**Moving.** `walk_to` and `run_to` go to a mark. The steps come from the distance, so give a duration that fits: walking covers about 300 units a second and running 900. The octopus uses `float_to`.

**Where to look.** `look_at` and `point` take an object, a part such as `memory#block_a`, a place on a character such as `octopus#head`, or a position. `look_at` also takes `camera`.

**Things in hand.** Balthazar's mug is in his right hand whenever no action other than walking uses `arm_right`.

Without an action a character still breathes, blinks and sways.

Recipes: [walking](cookbook/character_walk.md), [talking](cookbook/character_talk.md).

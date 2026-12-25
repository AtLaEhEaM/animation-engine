# Technical visuals

A [component](reference/components.md) is an object that draws itself from a description: code, a terminal, boxes and arrows, a flowchart, a table, a graph, a chart, steps, a formula, memory, an array. It arranges itself, and its actions change it: reveal lines, allocate a block, swap two cells.

**It knows its state.** Its actions are played in order of time, and one that makes no sense at its moment is refused with `E_COMPONENT_STATE`, such as pointing to a block that was never allocated. If showing the mistake is the point, `allow_invalid` allows it.

**Its parts have names**, such as `memory#block_a`, `code#line_3` or `sorting#cell_2`. Arrows, `point`, `look_at`, `focus` and effects can use them.

**Where to put it.** On the main monitor (`"parent": "main_monitor#screen"`) if characters talk about it, or on the environment `concept_stage` if it should fill the picture. Text must be readable: the engine warns below 24 pixels in the finished video. On the monitor in a wide shot, that means a size of 40 or more.

**Show one thing at a time.** Reveal parts as they are spoken of, and point at the one that matters.

Recipes: [code](cookbook/displaying_code.md), [memory and pointers](cookbook/memory_diagram.md), [sorting](cookbook/sorting.md).

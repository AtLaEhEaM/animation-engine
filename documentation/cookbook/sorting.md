<!-- Written by tools/gen_docs.py. Do not edit: change the engine or the examples and run it again. -->

# Show a sorting algorithm

From [`examples/visuals_demo`](../../examples/visuals_demo/project.json).

Cells are numbered from 0, and an index means the cell that is there at that moment: after a swap, the same index is another value.

Objects in `project.json`:

```json
{
  "id": "sorting",
  "type": "component",
  "component": "data.array",
  "stages": [
    "order"
  ],
  "layer": "characters_back",
  "transform": {
    "position": [
      960,
      560
    ]
  },
  "props": {
    "values": [
      7,
      3,
      9,
      1
    ],
    "cell_size": 210,
    "font_size": 84
  }
}
```

Clips in the timeline:

```json
{"id": "c14_compare", "type": "action", "target": "sorting", "action": "compare", "start_ms": 8000, "duration_ms": 500, "params": {"a": 0, "b": 1}}
```

```json
{"id": "c15_swap", "type": "action", "target": "sorting", "action": "swap", "start_ms": 8500, "duration_ms": 500, "params": {"a": 0, "b": 1}}
```

```json
{
  "id": "c16_insert",
  "type": "action",
  "target": "sorting",
  "action": "insert",
  "start_ms": 9000,
  "duration_ms": 500,
  "params": {
    "index": 2,
    "value": 5
  }
}
```

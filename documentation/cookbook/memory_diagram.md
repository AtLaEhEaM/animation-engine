<!-- Written by tools/gen_docs.py. Do not edit: change the engine or the examples and run it again. -->

# Build a memory diagram and animate a pointer

From [`examples/pointer_demo`](../../examples/pointer_demo/project.json).

The component knows what is alive. A variable must exist before it can point to something, and following a pointer to a freed block is an error unless `allow_invalid` says that the mistake is the point. Taking start times from spoken words keeps picture and voice together.

Objects in `project.json`:

```json
{
  "id": "memory_diagram",
  "type": "component",
  "component": "memory.stack_heap",
  "stages": [
    "concept"
  ],
  "layer": "characters_back",
  "transform": {
    "position": [
      960,
      540
    ]
  },
  "props": {
    "width": 1400,
    "height": 760,
    "stack_frames": [
      {
        "id": "main",
        "label": "main()"
      }
    ]
  }
}
```

Clips in the timeline:

```json
{
  "id": "m_variable",
  "type": "action",
  "target": "memory_diagram",
  "action": "add_variable",
  "duration_ms": 500,
  "start_ref": {
    "ref": "line_02",
    "edge": "start",
    "word": 4,
    "offset_ms": 0
  },
  "params": {
    "frame": "main",
    "id": "p",
    "type": "int*",
    "label": "p"
  }
}
```

```json
{
  "id": "m_alloc",
  "type": "action",
  "target": "memory_diagram",
  "action": "allocate",
  "duration_ms": 700,
  "start_ref": {
    "ref": "line_02",
    "edge": "start",
    "word": 6,
    "offset_ms": 0
  },
  "params": {
    "id": "block_a",
    "label": "int",
    "value": "42",
    "address": "0x5A10"
  }
}
```

```json
{
  "id": "m_connect",
  "type": "action",
  "target": "memory_diagram",
  "action": "connect_pointer",
  "duration_ms": 700,
  "start_ref": {
    "ref": "m_alloc",
    "edge": "end",
    "offset_ms": 0
  },
  "params": {
    "from": "p",
    "to": "block_a"
  }
}
```

```json
{
  "id": "m_deref",
  "type": "action",
  "target": "memory_diagram",
  "action": "dereference",
  "duration_ms": 1500,
  "start_ref": {
    "ref": "line_03",
    "edge": "start",
    "word": 2,
    "offset_ms": 0
  },
  "params": {
    "pointer": "p"
  }
}
```

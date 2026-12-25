<!-- Written by tools/gen_docs.py. Do not edit: change the engine or the examples and run it again. -->

# Show code

From [`examples/visuals_demo`](../../examples/visuals_demo/project.json).

Put a `code.window` on the main monitor or on the concept stage. Lines are numbered from 1. Lines that a reveal names are hidden until then.

Objects in `project.json`:

```json
{
  "id": "search",
  "type": "component",
  "component": "code.window",
  "parent": "main_monitor#screen",
  "transform": {
    "position": [
      800,
      450
    ]
  },
  "props": {
    "language": "cpp",
    "title": "search.cpp",
    "width": 1480,
    "font_size": 56,
    "source": "int find(const vector<int>& v, int x) {\n    for (int i = 0; i < v.size(); ++i)\n        if (v[i] == x) return i;\n    return -1;\n}"
  }
}
```

```json
{
  "id": "code",
  "type": "component",
  "component": "code.window",
  "stages": [
    "fix"
  ],
  "layer": "characters_back",
  "transform": {
    "position": [
      960,
      580
    ]
  },
  "props": {
    "language": "cpp",
    "title": "search.cpp",
    "width": 1500,
    "font_size": 52,
    "source": "int find(const vector<int>& v, int x) {\n    for (int i = 0; i < v.size(); ++i)\n        if (v[i] == x) return i;\n    return -1;\n}"
  }
}
```

Clips in the timeline:

```json
{
  "id": "c01_reveal_lines",
  "type": "action",
  "target": "search",
  "action": "reveal_lines",
  "start_ms": 0,
  "duration_ms": 1000,
  "params": {
    "from": 1,
    "to": 5
  }
}
```

```json
{
  "id": "c03_highlight_lines",
  "type": "action",
  "target": "search",
  "action": "highlight_lines",
  "start_ms": 1500,
  "duration_ms": 500,
  "params": {
    "from": 2,
    "to": 3
  }
}
```

```json
{
  "id": "c04_replace_lines",
  "type": "action",
  "target": "code",
  "action": "replace_lines",
  "start_ms": 2250,
  "duration_ms": 500,
  "params": {
    "from": 2,
    "to": 4,
    "source": "    auto at = lower_bound(v.begin(), v.end(), x);\n    return at - v.begin();"
  }
}
```

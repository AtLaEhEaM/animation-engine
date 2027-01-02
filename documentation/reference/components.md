<!-- Written by tools/gen_docs.py. Do not edit: change the engine or the examples and run it again. -->

# Technical visuals

Objects of the type `component` in the project. Their parts are written `object#part`; arrows, pointing and the camera can use them. Every example works after the ones before it.

| Component | What it shows |
| --- | --- |
| [`code.window`](#codewindow) | Source code in a window, with coloured syntax and line numbers. Lines are numbered from 1. Text shrinks if the longest line would not fit. |
| [`code.terminal`](#codeterminal) | A terminal in which commands are typed and answered. It scrolls when it is full. |
| [`diagram.box`](#diagrambox) | A labelled box. Boxes can be joined with diagram.connector. |
| [`diagram.connector`](#diagramconnector) | A line or arrow between two objects, parts or points. It follows them as they move. Points are relative to the connector's own position. |
| [`diagram.flowchart`](#diagramflowchart) | Boxes and arrows, arranged automatically. Decisions are diamonds; starts and ends are rounded. |
| [`diagram.table`](#diagramtable) | A table with a header. Rows and columns are numbered from 1, without the header. |
| [`diagram.graph`](#diagramgraph) | Nodes joined by edges, round or as boxes if their names are long, such as a tree or a network, in layers, on a circle or at given places. |
| [`diagram.chart`](#diagramchart) | Numbers as a picture. The values count up while it is drawn. Points are numbered from 1. |
| [`diagram.steps`](#diagramsteps) | A numbered list of steps that can be ticked off. Steps are numbered from 1. |
| [`diagram.math`](#diagrammath) | A formula in a small part of LaTeX: numbers, letters, operators, Greek letters, \frac, \sqrt, \sum, \prod, \int, \log and similar functions, scripts, \left( \right) and \text. |
| [`memory.stack_heap`](#memorystack_heap) | Stack frames with variables on the left, heap blocks on the right, and arrows for pointers. It knows what is alive: using something that was freed is an error unless allow_invalid says that the mistake is the point. |
| [`memory.blocks`](#memoryblocks) | A stretch of memory as cells with addresses. Cells are numbered from 0; an empty text is a free cell. |
| [`data.array`](#dataarray) | An array of cells with their indices, which start at 0. Indices in actions are those of that moment. |
| [`ui.clock`](#uiclock) | A clock whose hands or digits run to another time. Put it on the layer "overlay" to keep it in its place on the picture. |
| [`ui.meter`](#uimeter) | A bar that fills up, such as memory in use. It turns yellow and then red as it gets full. Put it on the layer "overlay" to keep it in its place on the picture. |
| [`backdrop.pattern`](#backdroppattern) | A moving background in the theme's colours "background", "pattern" and "pattern_2". Put it on the layer "background" with z 1, in the middle of the stage, as large as the stage's bounds. |

## `code.window`

Source code in a window, with coloured syntax and line numbers. Lines are numbered from 1. Text shrinks if the longest line would not fit.

Parts: `title`, `line_<number>`.

Fields of `props`:

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `font_size` | number, 12 to 200 | `44` |  |
| `height` | number, 100 to 4000 |  | Without it, the window is as high as its code. With it, code that does not fit can be reached with scroll_to. |
| `language` | `"cpp"`, `"c"`, `"python"`, `"json"`, `"bash"`, `"sql"`, `"text"` | `"cpp"` |  |
| `line_numbers` | boolean | `true` |  |
| `source` | string | needed |  |
| `title` | string | `""` |  |
| `width` | number, 200 to 4000 | `1200` |  |

```json
{
  "component": "code.window",
  "id": "it",
  "props": {
    "height": 340,
    "language": "cpp",
    "source": "#include <iostream>\n\nint main() {\n    int* p = new int(42);  // on the heap\n    std::cout << *p << \"\\n\";\n    delete p;\n}",
    "title": "main.cpp"
  },
  "stages": [
    "concept"
  ],
  "transform": {
    "position": [
      960,
      540
    ]
  },
  "type": "component"
}
```

### `reveal_lines`

Fades lines in one after another. They are hidden before.

Events: `line_revealed`.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `from` | integer, 1 to 2000 | needed |  |
| `to` | integer, 1 to 2000 |  | The same as from, if left out. |

```json
{
  "action": "reveal_lines",
  "duration_ms": 600,
  "id": "it_reveal_lines",
  "params": {
    "from": 1,
    "to": 3
  },
  "start_ms": 0,
  "target": "it",
  "type": "action"
}
```

### `type_lines`

Types lines character by character. They are hidden before.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `from` | integer, 1 to 2000 | needed |  |
| `to` | integer, 1 to 2000 |  | The same as from, if left out. |

```json
{"action": "type_lines", "duration_ms": 600, "id": "it_type_lines", "params": {"from": 4, "to": 7}, "start_ms": 0, "target": "it", "type": "action"}
```

### `highlight_lines`

Marks lines and dims the others, until the next highlight_lines or clear_highlight.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `from` | integer, 1 to 2000 | needed |  |
| `to` | integer, 1 to 2000 |  | The same as from, if left out. |

```json
{"action": "highlight_lines", "duration_ms": 600, "id": "it_highlight_lines", "params": {"from": 4}, "start_ms": 0, "target": "it", "type": "action"}
```

### `clear_highlight`

Ends the highlight.

No parameters.

```json
{"action": "clear_highlight", "duration_ms": 600, "id": "it_clear_highlight", "start_ms": 0, "target": "it", "type": "action"}
```

### `scroll_to`

Moves a line to the top, as far as the code goes. Needs a height.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `line` | integer, 1 to 2000 | needed |  |

```json
{"action": "scroll_to", "duration_ms": 600, "id": "it_scroll_to", "params": {"line": 4}, "start_ms": 0, "target": "it", "type": "action"}
```

### `replace_lines`

Puts other code in place of some lines. Lines below move, and are numbered anew.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `from` | integer, 1 to 2000 | needed |  |
| `source` | string | needed |  |
| `to` | integer, 1 to 2000 |  | The same as from, if left out. |

```json
{
  "action": "replace_lines",
  "duration_ms": 600,
  "id": "it_replace_lines",
  "params": {
    "from": 4,
    "source": "    auto p = std::make_unique<int>(42);\n    std::cout << *p << \"\\n\";",
    "to": 6
  },
  "start_ms": 0,
  "target": "it",
  "type": "action"
}
```

## `code.terminal`

A terminal in which commands are typed and answered. It scrolls when it is full.

Parts: `title`, `line_<number>`.

Fields of `props`:

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `font_size` | number, 12 to 200 | `40` |  |
| `height` | number, 100 to 4000 |  | Room for nine lines, if left out. |
| `lines` | list of string | `[]` | Output that is there from the start. |
| `prompt` | string | `"$ "` |  |
| `title` | string | `"Terminal"` |  |
| `width` | number, 200 to 4000 | `1200` |  |

```json
{
  "component": "code.terminal",
  "id": "it",
  "props": {
    "prompt": "$ ",
    "title": "build"
  },
  "stages": [
    "concept"
  ],
  "transform": {
    "position": [
      960,
      540
    ]
  },
  "type": "component"
}
```

### `type_command`

Types a command after the prompt.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `text` | string | needed |  |

```json
{
  "action": "type_command",
  "duration_ms": 600,
  "id": "it_type_command",
  "params": {
    "text": "g++ -O2 main.cpp -o demo && ./demo"
  },
  "start_ms": 0,
  "target": "it",
  "type": "action"
}
```

### `print_output`

Prints lines one after another, then shows a new prompt.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `lines` | list of string | needed |  |

```json
{
  "action": "print_output",
  "duration_ms": 600,
  "id": "it_print_output",
  "params": {
    "lines": [
      "42",
      "done"
    ]
  },
  "start_ms": 0,
  "target": "it",
  "type": "action"
}
```

### `clear`

Empties the terminal.

No parameters.

```json
{"action": "clear", "duration_ms": 600, "id": "it_clear", "start_ms": 0, "target": "it", "type": "action"}
```

## `diagram.box`

A labelled box. Boxes can be joined with diagram.connector.

Fields of `props`:

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `font_size` | number, 12 to 200 | `38` |  |
| `height` | number, 20 to 4000 | `150` |  |
| `label` | string | needed |  |
| `style` | `"default"`, `"accent"`, `"ok"`, `"warn"`, `"danger"`, `"muted"` | `"default"` |  |
| `width` | number, 20 to 4000 | `360` |  |

```json
{
  "component": "diagram.box",
  "id": "it",
  "props": {
    "label": "Load balancer",
    "style": "accent"
  },
  "stages": [
    "concept"
  ],
  "transform": {
    "position": [
      960,
      540
    ]
  },
  "type": "component"
}
```

### `appear`

Grows and fades in. The box is hidden before its first appear.

No parameters.

```json
{"action": "appear", "duration_ms": 600, "id": "it_appear", "start_ms": 0, "target": "it", "type": "action"}
```

### `highlight`

Lights the box up during the clip.

No parameters.

```json
{"action": "highlight", "duration_ms": 600, "id": "it_highlight", "start_ms": 0, "target": "it", "type": "action"}
```

### `pulse`

Swells twice.

No parameters.

```json
{"action": "pulse", "duration_ms": 600, "id": "it_pulse", "start_ms": 0, "target": "it", "type": "action"}
```

### `disappear`

Shrinks and fades out.

No parameters.

```json
{"action": "disappear", "duration_ms": 600, "id": "it_disappear", "start_ms": 0, "target": "it", "type": "action"}
```

## `diagram.connector`

A line or arrow between two objects, parts or points. It follows them as they move. Points are relative to the connector's own position.

Parts: `label`.

Fields of `props`:

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `arrow` | `"none"`, `"start"`, `"end"`, `"both"` | `"end"` |  |
| `font_size` | number, 12 to 200 | `30` |  |
| `from` | string or list of number, -1000000 to 1000000 | needed |  |
| `label` | string | `""` |  |
| `route` | `"straight"`, `"curved"`, `"elbow"` | `"straight"` |  |
| `stroke_width` | number, 1 to 60 | `6` |  |
| `style` | `"default"`, `"accent"`, `"ok"`, `"warn"`, `"danger"`, `"muted"` | `"default"` |  |
| `to` | string or list of number, -1000000 to 1000000 | needed |  |

```json
{
  "component": "diagram.connector",
  "id": "it",
  "props": {
    "from": [
      -300,
      0
    ],
    "label": "request",
    "route": "curved",
    "to": [
      300,
      120
    ]
  },
  "stages": [
    "concept"
  ],
  "transform": {
    "position": [
      960,
      540
    ]
  },
  "type": "component"
}
```

### `draw`

Draws the line from its start to its end. It is hidden before its first draw.

No parameters.

```json
{"action": "draw", "duration_ms": 600, "id": "it_draw", "start_ms": 0, "target": "it", "type": "action"}
```

### `flow`

Sends dots along the line.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `count` | integer, 1 to 20 | `3` |  |

```json
{"action": "flow", "duration_ms": 600, "id": "it_flow", "params": {"count": 4}, "start_ms": 0, "target": "it", "type": "action"}
```

### `highlight`

Lights the line up during the clip.

No parameters.

```json
{"action": "highlight", "duration_ms": 600, "id": "it_highlight", "start_ms": 0, "target": "it", "type": "action"}
```

### `retract`

Takes the line back to its start.

No parameters.

```json
{"action": "retract", "duration_ms": 600, "id": "it_retract", "start_ms": 0, "target": "it", "type": "action"}
```

## `diagram.flowchart`

Boxes and arrows, arranged automatically. Decisions are diamonds; starts and ends are rounded.

Parts: `<node id>`.

Fields of `props`:

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `direction` | `"down"`, `"right"` | `"down"` |  |
| `edges` | list of object with `from` (string), `label`? (string), `to` (string) | `[]` |  |
| `font_size` | number, 12 to 200 | `34` |  |
| `height` | number, 100 to 4000 | `800` |  |
| `nodes` | list of object with `id` (string), `kind`? (`"process"`, `"decision"`, `"start"`, `"end"`), `label` (string) | needed |  |
| `width` | number, 100 to 4000 | `1200` |  |

```json
{
  "component": "diagram.flowchart",
  "id": "it",
  "props": {
    "edges": [
      {
        "from": "start",
        "to": "check"
      },
      {
        "from": "check",
        "label": "no",
        "to": "load"
      },
      {
        "from": "load",
        "to": "store"
      },
      {
        "from": "store",
        "to": "answer"
      },
      {
        "from": "check",
        "label": "yes",
        "to": "answer"
      }
    ],
    "nodes": [
      {
        "id": "start",
        "kind": "start",
        "label": "Request"
      },
      {
        "id": "check",
        "kind": "decision",
        "label": "In cache?"
      },
      {
        "id": "load",
        "label": "Read database"
      },
      {
        "id": "store",
        "label": "Store in cache"
      },
      {
        "id": "answer",
        "kind": "end",
        "label": "Answer"
      }
    ]
  },
  "stages": [
    "concept"
  ],
  "transform": {
    "position": [
      960,
      540
    ]
  },
  "type": "component"
}
```

### `reveal_node`

Brings a node in, with its edges to nodes already there. It is hidden before.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `node` | string | needed |  |

```json
{"action": "reveal_node", "duration_ms": 600, "id": "it_reveal_node", "params": {"node": "start"}, "start_ms": 0, "target": "it", "type": "action"}
```

### `reveal_all`

Brings in all nodes that have not been revealed yet, one after another.

No parameters.

```json
{"action": "reveal_all", "duration_ms": 600, "id": "it_reveal_all", "start_ms": 0, "target": "it", "type": "action"}
```

### `walk_path`

Sends a token along edges and lights up what it passes.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `path` | list of string | needed | IDs of nodes, each joined to the next by an edge. |

```json
{
  "action": "walk_path",
  "duration_ms": 600,
  "id": "it_walk_path",
  "params": {
    "path": [
      "start",
      "check",
      "load",
      "store",
      "answer"
    ]
  },
  "start_ms": 0,
  "target": "it",
  "type": "action"
}
```

## `diagram.table`

A table with a header. Rows and columns are numbered from 1, without the header.

Parts: `header`, `row_<number>`, `cell_<row>_<column>`.

Fields of `props`:

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `columns` | list of string | needed |  |
| `font_size` | number, 12 to 200 | `38` |  |
| `rows` | list of list of string or number | needed |  |
| `width` | number, 100 to 4000 | `1200` |  |

```json
{
  "component": "diagram.table",
  "id": "it",
  "props": {
    "columns": [
      "Operation",
      "Array",
      "Linked list"
    ],
    "rows": [
      [
        "Read by index",
        "O(1)",
        "O(n)"
      ],
      [
        "Insert in front",
        "O(n)",
        "?"
      ],
      [
        "Search",
        "O(n)",
        "O(n)"
      ]
    ]
  },
  "stages": [
    "concept"
  ],
  "transform": {
    "position": [
      960,
      540
    ]
  },
  "type": "component"
}
```

### `reveal_row`

Brings a row in. It is hidden before.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `row` | integer, 1 to 40 | needed |  |

```json
{"action": "reveal_row", "duration_ms": 600, "id": "it_reveal_row", "params": {"row": 3}, "start_ms": 0, "target": "it", "type": "action"}
```

### `highlight_cell`

Marks a cell during the clip.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `column` | integer, 1 to 12 | needed |  |
| `row` | integer, 1 to 40 | needed |  |

```json
{
  "action": "highlight_cell",
  "duration_ms": 600,
  "id": "it_highlight_cell",
  "params": {
    "column": 2,
    "row": 1
  },
  "start_ms": 0,
  "target": "it",
  "type": "action"
}
```

### `set_cell`

Changes the text of a cell.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `column` | integer, 1 to 12 | needed |  |
| `row` | integer, 1 to 40 | needed |  |
| `value` | string or number | needed |  |

```json
{
  "action": "set_cell",
  "duration_ms": 600,
  "id": "it_set_cell",
  "params": {
    "column": 3,
    "row": 2,
    "value": "O(1)"
  },
  "start_ms": 0,
  "target": "it",
  "type": "action"
}
```

## `diagram.graph`

Nodes joined by edges, round or as boxes if their names are long, such as a tree or a network, in layers, on a circle or at given places.

Parts: `<node id>`.

Fields of `props`:

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `directed` | boolean | `true` |  |
| `edges` | list of object with `from` (string), `label`? (string), `to` (string) | `[]` |  |
| `font_size` | number, 12 to 200 | `38` |  |
| `height` | number, 100 to 4000 | `700` |  |
| `layout` | `"layered"`, `"circle"`, `"manual"` | `"layered"` |  |
| `node_size` | number, 20 to 600 | `110` |  |
| `nodes` | list of object with `id` (string), `label`? (string), `position`? (list of number, -4000 to 4000) | needed |  |
| `width` | number, 100 to 4000 | `1200` |  |

```json
{
  "component": "diagram.graph",
  "id": "it",
  "props": {
    "edges": [
      {
        "from": "a",
        "to": "b"
      },
      {
        "from": "a",
        "to": "c"
      },
      {
        "from": "b",
        "to": "d"
      },
      {
        "from": "b",
        "to": "e"
      }
    ],
    "height": 560,
    "nodes": [
      {
        "id": "a",
        "label": "8"
      },
      {
        "id": "b",
        "label": "3"
      },
      {
        "id": "c",
        "label": "10"
      },
      {
        "id": "d",
        "label": "1"
      },
      {
        "id": "e",
        "label": "6"
      }
    ],
    "width": 900
  },
  "stages": [
    "concept"
  ],
  "transform": {
    "position": [
      960,
      540
    ]
  },
  "type": "component"
}
```

### `reveal`

Brings nodes in one after another, all of them if none are named. They are hidden before.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `nodes` | list of string |  |  |

```json
{"action": "reveal", "duration_ms": 600, "id": "it_reveal", "start_ms": 0, "target": "it", "type": "action"}
```

### `visit`

Marks a node as visited. The mark stays.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `node` | string | needed |  |

```json
{"action": "visit", "duration_ms": 600, "id": "it_visit", "params": {"node": "a"}, "start_ms": 0, "target": "it", "type": "action"}
```

### `highlight_path`

Sends a token along edges and lights up what it passes.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `path` | list of string | needed | IDs of nodes, each joined to the next by an edge. |

```json
{
  "action": "highlight_path",
  "duration_ms": 600,
  "id": "it_highlight_path",
  "params": {
    "path": [
      "a",
      "b",
      "e"
    ]
  },
  "start_ms": 0,
  "target": "it",
  "type": "action"
}
```

## `diagram.chart`

Numbers as a picture. The values count up while it is drawn. Points are numbered from 1.

Parts: `point_<series>_<number>`.

Fields of `props`:

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `axes` | object with `categories`? (list of string or number), `maximum`? (number, -1000000000 to 1000000000), `minimum`? (number, -1000000000 to 1000000000), `x_label`? (string), `y_label`? (string) | `{}` |  |
| `font_size` | number, 12 to 200 | `32` |  |
| `height` | number, 200 to 4000 | `700` |  |
| `kind` | `"line"`, `"bar"`, `"race"`, `"pie"`, `"icons"` | needed | line: how something grows. bar: a comparison. race: lying bars that run until the biggest wins. pie: parts of a whole. icons: rows of dots to count. The last three show one series of at most 8 values, with a category for each. |
| `series` | list of object with `color`? (string), `name` (string), `values` (list of number, -1000000000 to 1000000000) | needed |  |
| `width` | number, 200 to 4000 | `1200` |  |
| `winner` | `"biggest"`, `"smallest"`, `"none"` | `"biggest"` | Which value lights up at the end. Take smallest where less is better. |

```json
{
  "component": "diagram.chart",
  "id": "it",
  "props": {
    "axes": {
      "categories": [
        10,
        20,
        40,
        80,
        160
      ],
      "x_label": "Items",
      "y_label": "Comparisons"
    },
    "kind": "line",
    "series": [
      {
        "name": "Linear search",
        "values": [
          10,
          20,
          40,
          80,
          160
        ]
      },
      {
        "name": "Binary search",
        "values": [
          4,
          5,
          6,
          7,
          8
        ]
      }
    ]
  },
  "stages": [
    "concept"
  ],
  "transform": {
    "position": [
      960,
      540
    ]
  },
  "type": "component"
}
```

### `draw`

Draws the chart while its numbers count up. It is hidden before.

No parameters.

```json
{"action": "draw", "duration_ms": 600, "id": "it_draw", "start_ms": 0, "target": "it", "type": "action"}
```

### `highlight_point`

Points out one value during the clip.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `point` | integer, 1 to 200 | needed |  |
| `series` | string |  | The first series, if left out. |

```json
{
  "action": "highlight_point",
  "duration_ms": 600,
  "id": "it_highlight_point",
  "params": {
    "point": 5,
    "series": "Binary search"
  },
  "start_ms": 0,
  "target": "it",
  "type": "action"
}
```

## `diagram.steps`

A numbered list of steps that can be ticked off. Steps are numbered from 1.

Parts: `step_<number>`.

Fields of `props`:

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `font_size` | number, 12 to 200 | `44` |  |
| `items` | list of string | needed |  |
| `width` | number, 100 to 4000 | `1000` |  |

```json
{
  "component": "diagram.steps",
  "id": "it",
  "props": {
    "items": [
      "Preprocess",
      "Compile",
      "Assemble",
      "Link"
    ]
  },
  "stages": [
    "concept"
  ],
  "transform": {
    "position": [
      960,
      540
    ]
  },
  "type": "component"
}
```

### `reveal_step`

Brings a step in. It is hidden before.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `step` | integer, 1 to 12 | needed |  |

```json
{"action": "reveal_step", "duration_ms": 600, "id": "it_reveal_step", "params": {"step": 4}, "start_ms": 0, "target": "it", "type": "action"}
```

### `complete_step`

Ticks a step off.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `step` | integer, 1 to 12 | needed |  |

```json
{"action": "complete_step", "duration_ms": 600, "id": "it_complete_step", "params": {"step": 1}, "start_ms": 0, "target": "it", "type": "action"}
```

## `diagram.math`

A formula in a small part of LaTeX: numbers, letters, operators, Greek letters, \frac, \sqrt, \sum, \prod, \int, \log and similar functions, scripts, \left( \right) and \text.

Fields of `props`:

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `font_size` | number, 12 to 400 | `96` |  |
| `latex` | string | needed |  |
| `width` | number, 50 to 4000 |  | The formula shrinks if it is wider than this. |

```json
{
  "component": "diagram.math",
  "id": "it",
  "props": {
    "latex": "\\text{softmax}(z)_i = \\frac{e^{z_i}}{\\sum_{j=1}^{n} e^{z_j}}"
  },
  "stages": [
    "concept"
  ],
  "transform": {
    "position": [
      960,
      540
    ]
  },
  "type": "component"
}
```

### `reveal`

Writes the formula from left to right. It is hidden before.

No parameters.

```json
{"action": "reveal", "duration_ms": 600, "id": "it_reveal", "start_ms": 0, "target": "it", "type": "action"}
```

### `highlight_term`

Colours a part of the formula during the clip.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `occurrence` | integer, 1 to 100 | `1` |  |
| `term` | string | needed | A piece of "latex", written exactly as there. |

```json
{
  "action": "highlight_term",
  "duration_ms": 600,
  "id": "it_highlight_term",
  "params": {
    "term": "\\sum_{j=1}^{n} e^{z_j}"
  },
  "start_ms": 0,
  "target": "it",
  "type": "action"
}
```

## `memory.stack_heap`

Stack frames with variables on the left, heap blocks on the right, and arrows for pointers. It knows what is alive: using something that was freed is an error unless allow_invalid says that the mistake is the point.

Parts: `stack`, `heap`, `<id of a frame, variable or block>`, `pointer_<variable>`.

Fields of `props`:

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `blocks` | list of object with `address`? (string), `id` (string), `label`? (string), `value`? (string or number) | `[]` |  |
| `font_size` | number, 12 to 200 | `36` |  |
| `height` | number, 200 to 4000 | `760` |  |
| `show_addresses` | boolean | `true` |  |
| `stack_frames` | list of object with `id` (string), `label`? (string), `variables`? (list of object with `id` (string), `label`? (string), `points_to`? (string), `type`? (string), `value`? (string or number)) | `[]` |  |
| `width` | number, 300 to 4000 | `1400` |  |

```json
{
  "component": "memory.stack_heap",
  "id": "it",
  "props": {
    "stack_frames": [
      {
        "id": "main",
        "label": "main()",
        "variables": [
          {
            "id": "count",
            "type": "int",
            "value": 3
          }
        ]
      }
    ]
  },
  "stages": [
    "concept"
  ],
  "transform": {
    "position": [
      960,
      540
    ]
  },
  "type": "component"
}
```

### `push_frame`

Puts a new frame below the others.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `id` | string | needed |  |
| `label` | string |  |  |

```json
{
  "action": "push_frame",
  "duration_ms": 600,
  "id": "it_push_frame",
  "params": {
    "id": "load",
    "label": "load()"
  },
  "start_ms": 0,
  "target": "it",
  "type": "action"
}
```

### `add_variable`

Adds a variable to a frame. A pointer without a value shows "?".

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `frame` | string | needed |  |
| `id` | string | needed |  |
| `label` | string |  |  |
| `type` | string |  |  |
| `value` | string or number |  |  |

```json
{
  "action": "add_variable",
  "duration_ms": 600,
  "id": "it_add_variable",
  "params": {
    "frame": "main",
    "id": "p",
    "label": "p",
    "type": "int*"
  },
  "start_ms": 0,
  "target": "it",
  "type": "action"
}
```

### `allocate`

Puts a new block on the heap.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `address` | string |  | Made up if left out. |
| `id` | string | needed |  |
| `label` | string |  |  |
| `value` | string or number |  |  |

```json
{
  "action": "allocate",
  "duration_ms": 600,
  "id": "it_allocate",
  "params": {
    "address": "0x5A10",
    "id": "block_a",
    "label": "int",
    "value": 42
  },
  "start_ms": 0,
  "target": "it",
  "type": "action"
}
```

### `connect_pointer`

Lets a variable point to a block or another variable.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `from` | string | needed |  |
| `to` | string | needed |  |

```json
{
  "action": "connect_pointer",
  "duration_ms": 600,
  "id": "it_connect_pointer",
  "params": {
    "from": "p",
    "to": "block_a"
  },
  "start_ms": 0,
  "target": "it",
  "type": "action"
}
```

### `dereference`

Follows a pointer to what it points to.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `allow_invalid` | boolean | `false` | Draws a mistake in red instead of refusing it. |
| `pointer` | string | needed |  |

```json
{"action": "dereference", "duration_ms": 600, "id": "it_dereference", "params": {"pointer": "p"}, "start_ms": 0, "target": "it", "type": "action"}
```

### `set_value`

Changes the value of a variable or block.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `allow_invalid` | boolean | `false` | Draws a mistake in red instead of refusing it. |
| `id` | string | needed |  |
| `value` | string or number | needed |  |

```json
{
  "action": "set_value",
  "duration_ms": 600,
  "id": "it_set_value",
  "params": {
    "id": "block_a",
    "value": 7
  },
  "start_ms": 0,
  "target": "it",
  "type": "action"
}
```

### `highlight`

Lights something up during the clip.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `id` | string | needed |  |

```json
{"action": "highlight", "duration_ms": 600, "id": "it_highlight", "params": {"id": "count"}, "start_ms": 0, "target": "it", "type": "action"}
```

### `pop_frame`

Removes the newest frame with its variables.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `id` | string |  |  |

```json
{"action": "pop_frame", "duration_ms": 600, "id": "it_pop_frame", "params": {"id": "load"}, "start_ms": 0, "target": "it", "type": "action"}
```

### `move_object`

Hands what one variable points to over to another, as std::move does. The first becomes nullptr.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `from` | string | needed |  |
| `to` | string | needed |  |

```json
{
  "action": "move_object",
  "duration_ms": 600,
  "id": "it_move_object",
  "params": {
    "from": "p",
    "to": "count"
  },
  "start_ms": 0,
  "target": "it",
  "type": "action"
}
```

### `disconnect_pointer`

Makes a pointer nullptr.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `from` | string | needed |  |

```json
{
  "action": "disconnect_pointer",
  "duration_ms": 600,
  "id": "it_disconnect_pointer",
  "params": {
    "from": "count"
  },
  "start_ms": 0,
  "target": "it",
  "type": "action"
}
```

### `mark_leaked`

Marks a block that nothing points to any more.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `id` | string | needed |  |

```json
{"action": "mark_leaked", "duration_ms": 600, "id": "it_mark_leaked", "params": {"id": "block_a"}, "start_ms": 0, "target": "it", "type": "action"}
```

### `free`

Frees a block. It stays visible in grey, and pointers to it turn red.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `allow_invalid` | boolean | `false` | Draws a mistake in red instead of refusing it. |
| `id` | string | needed |  |

```json
{"action": "free", "duration_ms": 600, "id": "it_free", "params": {"id": "block_a"}, "start_ms": 0, "target": "it", "type": "action"}
```

## `memory.blocks`

A stretch of memory as cells with addresses. Cells are numbered from 0; an empty text is a free cell.

Parts: `cell_<number>`.

Fields of `props`:

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `cell_bytes` | integer, 1 to 65536 | `1` |  |
| `cell_height` | number, 20 to 600 | `110` |  |
| `cell_width` | number, 20 to 600 | `150` |  |
| `cells` | list of string or number | needed |  |
| `columns` | integer, 1 to 32 | `8` |  |
| `font_size` | number, 12 to 200 | `38` |  |
| `show_addresses` | boolean | `true` |  |
| `start_address` | string | `"0x1000"` |  |

```json
{
  "component": "memory.blocks",
  "id": "it",
  "props": {
    "cells": [
      "H",
      "i",
      "!",
      "\\0",
      "",
      "",
      "",
      ""
    ],
    "start_address": "0x7F20"
  },
  "stages": [
    "concept"
  ],
  "transform": {
    "position": [
      960,
      540
    ]
  },
  "type": "component"
}
```

### `fill`

Writes a value into cells one after another.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `from` | integer, 0 to 1000 | needed |  |
| `to` | integer, 0 to 1000 |  | The same as from, if left out. |
| `value` | string or number | needed |  |

```json
{
  "action": "fill",
  "duration_ms": 600,
  "id": "it_fill",
  "params": {
    "from": 4,
    "to": 7,
    "value": "2A"
  },
  "start_ms": 0,
  "target": "it",
  "type": "action"
}
```

### `highlight_range`

Frames cells during the clip, with a label above.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `from` | integer, 0 to 1000 | needed |  |
| `label` | string | `""` |  |
| `to` | integer, 0 to 1000 |  | The same as from, if left out. |

```json
{
  "action": "highlight_range",
  "duration_ms": 600,
  "id": "it_highlight_range",
  "params": {
    "from": 4,
    "label": "int, 4 bytes",
    "to": 7
  },
  "start_ms": 0,
  "target": "it",
  "type": "action"
}
```

### `clear`

Empties cells.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `from` | integer, 0 to 1000 | needed |  |
| `to` | integer, 0 to 1000 |  | The same as from, if left out. |

```json
{"action": "clear", "duration_ms": 600, "id": "it_clear", "params": {"from": 0, "to": 3}, "start_ms": 0, "target": "it", "type": "action"}
```

## `data.array`

An array of cells with their indices, which start at 0. Indices in actions are those of that moment.

Parts: `cell_<index>`.

Fields of `props`:

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `cell_size` | number, 20 to 600 | `140` | Width and height of a cell. Cells touch, so it is also the distance between their middles. The row is centred on the object's position, with the indices below it. |
| `font_size` | number, 12 to 200 | `48` |  |
| `labels` | list of string |  | Shown under the cells instead of the indices. |
| `show_index` | boolean | `true` |  |
| `values` | list of string or number | needed |  |

```json
{
  "component": "data.array",
  "id": "it",
  "props": {
    "values": [
      7,
      3,
      9,
      1,
      5
    ]
  },
  "stages": [
    "concept"
  ],
  "transform": {
    "position": [
      960,
      540
    ]
  },
  "type": "component"
}
```

### `compare`

Lifts two cells during the clip.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `a` | integer, 0 to 1000 | needed |  |
| `b` | integer, 0 to 1000 | needed |  |

```json
{"action": "compare", "duration_ms": 600, "id": "it_compare", "params": {"a": 0, "b": 1}, "start_ms": 0, "target": "it", "type": "action"}
```

### `swap`

Lets two cells change places.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `a` | integer, 0 to 1000 | needed |  |
| `b` | integer, 0 to 1000 | needed |  |

```json
{"action": "swap", "duration_ms": 600, "id": "it_swap", "params": {"a": 0, "b": 1}, "start_ms": 0, "target": "it", "type": "action"}
```

### `set_value`

Changes the value of a cell.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `index` | integer, 0 to 1000 | needed |  |
| `value` | string or number | needed |  |

```json
{"action": "set_value", "duration_ms": 600, "id": "it_set_value", "params": {"index": 2, "value": 8}, "start_ms": 0, "target": "it", "type": "action"}
```

### `highlight`

Marks a cell or a range during the clip.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `from` | integer, 0 to 1000 | needed |  |
| `to` | integer, 0 to 1000 |  | The same as from, if left out. |

```json
{"action": "highlight", "duration_ms": 600, "id": "it_highlight", "params": {"from": 1, "to": 3}, "start_ms": 0, "target": "it", "type": "action"}
```

### `insert`

Puts a new cell in. Those after it move on.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `index` | integer, 0 to 1000 | needed |  |
| `value` | string or number | needed |  |

```json
{"action": "insert", "duration_ms": 600, "id": "it_insert", "params": {"index": 2, "value": 4}, "start_ms": 0, "target": "it", "type": "action"}
```

### `remove`

Takes a cell out. Those after it move up.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `index` | integer, 0 to 1000 | needed |  |

```json
{"action": "remove", "duration_ms": 600, "id": "it_remove", "params": {"index": 0}, "start_ms": 0, "target": "it", "type": "action"}
```

## `ui.clock`

A clock whose hands or digits run to another time. Put it on the layer "overlay" to keep it in its place on the picture.

Parts: `face`.

Fields of `props`:

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `label` | string | `""` |  |
| `size` | number, 40 to 2000 | `240` |  |
| `style` | `"hands"`, `"digital"` | `"hands"` |  |
| `time` | string | `"09:00"` | Hours and minutes, from 00:00 to 23:59. |

```json
{
  "component": "ui.clock",
  "id": "it",
  "props": {
    "label": "Hour 1",
    "time": "09:00"
  },
  "stages": [
    "concept"
  ],
  "transform": {
    "position": [
      960,
      540
    ]
  },
  "type": "component"
}
```

### `run_to`

Runs forward to a time, if need be past midnight.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `time` | string | needed |  |

```json
{"action": "run_to", "duration_ms": 600, "id": "it_run_to", "params": {"time": "12:30"}, "start_ms": 0, "target": "it", "type": "action"}
```

### `highlight`

Lights the clock up during the clip.

No parameters.

```json
{"action": "highlight", "duration_ms": 600, "id": "it_highlight", "start_ms": 0, "target": "it", "type": "action"}
```

## `ui.meter`

A bar that fills up, such as memory in use. It turns yellow and then red as it gets full. Put it on the layer "overlay" to keep it in its place on the picture.

Parts: `bar`.

Fields of `props`:

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `danger_at` | number, 0 to 100 | `88` | Percent of the bar from which on it is red. |
| `font_size` | number, 12 to 200 | `40` |  |
| `height` | number, 12 to 400 | `56` |  |
| `label` | string | needed |  |
| `maximum` | number, above 0 to 1000000 | `100` |  |
| `unit` | string | `"%"` |  |
| `value` | number, 0 to 1000000 | `0` |  |
| `warn_at` | number, 0 to 100 | `65` | Percent of the bar from which on it is yellow. |
| `width` | number, 80 to 4000 | `460` |  |

```json
{
  "component": "ui.meter",
  "id": "it",
  "props": {
    "label": "Memory",
    "value": 12
  },
  "stages": [
    "concept"
  ],
  "transform": {
    "position": [
      960,
      540
    ]
  },
  "type": "component"
}
```

### `set_value`

Moves the bar to another value.

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `value` | number, 0 to 1000000 | needed |  |

```json
{"action": "set_value", "duration_ms": 600, "id": "it_set_value", "params": {"value": 96}, "start_ms": 0, "target": "it", "type": "action"}
```

### `pulse`

Swells and lights up during the clip.

No parameters.

```json
{"action": "pulse", "duration_ms": 600, "id": "it_pulse", "start_ms": 0, "target": "it", "type": "action"}
```

## `backdrop.pattern`

A moving background in the theme's colours "background", "pattern" and "pattern_2". Put it on the layer "background" with z 1, in the middle of the stage, as large as the stage's bounds.

Fields of `props`:

| Name | Value | Default | Meaning |
| --- | --- | --- | --- |
| `bright` | boolean | `false` | In the colours "accent" and "warn". For behind a character, not behind text. |
| `colors` | list of string |  | Instead of the theme's: the colour behind and the two of the pattern. |
| `height` | number, 200 to 4000 | `1188` |  |
| `pattern` | `"waves"`, `"lines"`, `"rays"`, `"dots"`, `"grid"`, `"code"` | needed | waves: rolling hills. lines: streaks that shoot past. rays: a turning sunburst. dots: comic print that drifts. grid: a floor that rushes closer, under a sun. code: falling zeros and ones. |
| `speed` | number, 0 to 5 | `1` |  |
| `width` | number, 200 to 4000 | `2112` |  |

```json
{
  "component": "backdrop.pattern",
  "id": "it",
  "props": {
    "pattern": "waves"
  },
  "stages": [
    "concept"
  ],
  "transform": {
    "position": [
      960,
      540
    ]
  },
  "type": "component"
}
```

### `flash`

Lights up during the clip. Good on a punch line.

No parameters.

```json
{"action": "flash", "duration_ms": 600, "id": "it_flash", "start_ms": 0, "target": "it", "type": "action"}
```

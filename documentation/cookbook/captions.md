<!-- Written by tools/gen_docs.py. Do not edit: change the engine or the examples and run it again. -->

# Show captions, with or without voices

From [`examples/memory_leak`](../../examples/memory_leak/project.json).

One text on the layer `overlay` is enough for all captions. It starts as a space, and a `set` clip on its `text` changes the words. With voices, start each clip from a spoken word, as here. Without voices, give `start_ms` instead of `start_ref`, and leave about a second for every three words. List every stage it is needed on. These captions are part of the picture; the files `video.srt` and `video.vtt` come from the dialogue.

Objects in `project.json`:

```json
{
  "id": "caption",
  "type": "text",
  "text": " ",
  "style": "title",
  "size": 84,
  "stages": [
    "studio",
    "word",
    "heap",
    "loop",
    "title",
    "chart",
    "ram",
    "crash",
    "fix",
    "smart",
    "clean",
    "sum"
  ],
  "layer": "overlay",
  "transform": {
    "position": [
      960,
      950
    ]
  },
  "color": "#FFFFFF",
  "stroke": "#0A0D12",
  "stroke_width": 20
}
```

Clips in the timeline:

```json
{
  "id": "caption_text_01",
  "type": "set",
  "target": "caption",
  "property": "text",
  "start_ref": {
    "ref": "hook",
    "edge": "start",
    "word": 0
  },
  "value": "My computer"
}
```

```json
{
  "id": "caption_text_02",
  "type": "set",
  "target": "caption",
  "property": "text",
  "start_ref": {
    "ref": "hook",
    "edge": "start",
    "word": 2
  },
  "value": "just DIED"
}
```

```json
{
  "id": "caption_text_03",
  "type": "set",
  "target": "caption",
  "property": "text",
  "start_ref": {
    "ref": "hook",
    "edge": "start",
    "word": 4
  },
  "value": "Again"
}
```

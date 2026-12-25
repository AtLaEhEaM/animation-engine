# Architecture

[SPEC.md](../SPEC.md) is the authority. This is the short version.

```
people, agents -> command line -----------------+
AI programs    -> orchestrator/mcp (Python) -> serve (JSON-RPC)
                                                 |
                        registry: one list of operations
                                                 |
      compile + rig  ->  render, audio  ->  export  ->  FFmpeg
```

1. **Load.** `project.json` and the timeline are checked against their schemas, then against everything the engine knows: names, times, channels, the state of diagrams.
2. **Compile.** References become milliseconds. Actions, presets and keyframes become simple clips on single properties, sorted by time.
3. **Evaluate.** What a frame looks like is a function of the project and the time alone. No frame needs the one before it. This is why frames can be drawn in any order, on many threads, and repeated exactly.
4. **Draw.** The graphics card draws through Direct3D 12 or Vulkan. Blend2D does it on the CPU where there is no card, and is the reference in tests.
5. **Export.** Each chunk is encoded separately and kept. A chunk is made again only if its pictures change. Then the chunks are joined and the sound is added.

**One registry.** `engine/src/registry` lists every operation once, with parameters, result, access class, description and example. The command line, `serve`, the MCP tools, the capability manifest and `documentation/reference` all come from it. Actions, properties and effects are tables in `engine/src/compile/catalog.cpp`; components describe themselves in `engine/src/visuals`. Tests run every example.

**To add something**, register it there with a description and an example, then run `python tools/gen_docs.py engine/bin/animator`. CI fails if the reference is out of date. Making videos never involves changing the engine.

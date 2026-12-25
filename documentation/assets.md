# Assets

The [library](reference/assets.md) in `assets/` has pictures, sprite sheets, music and sound effects. `animator assets list` shows it, and `animator assets inspect <id>` shows one with the line that pins it.

A project names each asset it uses under `assets` with its **version**. An approved version never changes: a new picture gets a new number, so old projects look as they always did. Each file's hash is checked before use.

Voice files belong to the project, not to the library, and are in its `audio/` folder.

The library is read-only for projects and agents. New assets are added by the engine's developers for now (`tools/make_audio_assets.py`, `tools/make_placeholder_assets.py`); importing them with checks and approval comes with the orchestrator. The rules are in section 11 of [SPEC.md](../SPEC.md).

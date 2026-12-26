# Sound

The timeline's `audio` has three lists: `dialogue`, `music` and `sfx`. The engine mixes them the same way every time.

- **Music** gets quieter while someone speaks (`duck_db`), and `loop` repeats it.
- **Effects** can be placed by hand, or by event: `audio_mix.event_sounds` in the project gives an event, such as `footstep` or `landed`, a sound that plays each time it happens. The [actions](reference/actions.md) list their events. Any clip can send one of its own when it ends, with `on_complete`.
- **Loudness** is brought to -14 LUFS, as video sites expect, with peaks of the mix below -1 dBTP. Compression to AAC can add a little. There is no need to make files equally loud first.

**Voices.** A line has a WAV or OGG file and an alignment, which gives the time of every word. `tools/make_voices.py` makes both from the text with Kokoro's stock voices (`tools/get_kokoro.py` fetches them), and writes the length of each line into the timeline. Voices of real people are not cloned. The alignment also makes the subtitles and lets clips start on a word.

The videos that the pipeline makes choose their effects in `orchestrator/pipeline/sound.py`. `tools/make_bop_audio.py` makes the music and effects that they use.

The [library](reference/assets.md) has music and effects that were computed for this project, so nobody else has rights to them.

Recipe: [a complete video](cookbook/complete_video.md).

# Personal Bug Tracker (ben fork)

## Open

- `MP3 menu music takes a lot of CPU time`
  - Decoding in software takes about 40% of a frame. Music is mixed about 740 ms ahead, so slow SD access and busy frames no longer interrupt it.
  - Idea: libdragon's ULC codec, which decodes on the RSP. See the [ULC investigation](./72_ulc_bgm_performance_investigation.md).

- More in [what is still open for speed and stability](./73_performance_and_stability_todo.md).

## Fixed

- `WAV64 BGM wrapper crash`: the menu wrapped WAV64 files to measure their level, and that crashed at boot. The wrapper went away in `a62070fd`. The visualizer now measures what is mixed, so it moves with WAV64 music too.
- `Playlist grid overlay leaking into non-grid mode`: it was an old message drawn over the list, removed in `9cf5c5a5`.

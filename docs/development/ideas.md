# Ideas

## Rank 1: Best ROI (Do First)
- Accurate session lifecycle API in SC64 settings:
  - `active`, `rom_id`, `duration_sec`, `last_end_epoch`, `end_reason`.
- Stable game identity beyond path matching (ROM-derived ID) so stats survive renames/moves.
- Smart random v2 using telemetry (`neglected`, `short-session`, `favorites`, `party`).
- Save confidence panel in ROM details:
  - last writeback time, pending writeback, warning states.
- Weekly/monthly playtime + streaks view.

## Rank 2: Strong UX/Fun Upgrades
- Session timeline view (last N sessions with duration + end reason).
- Quick tags per game (`beaten`, `wishlist`, `drop-in`) + filter shortcuts.
- Playlist scene packs:
  - theme + music + background + visualizer preset + text panel alpha.
- "Now Playing" mini-OSD for menu music.
- Challenge mode + party mode launchers based on curated playlists.
- Emulator experience upgrades:
  - give two games with the same name on different consoles their own saves: [Two games that share one save](./shared_saves.md).
  - emulator details page should show which core will be used, expected save type, and whether a matching emulator binary exists in `/menu/emulators`.
  - add per-core compatibility / caveat notes (for example header stripping, save quirks, unsupported mappers/chips, likely performance issues).
  - surface emulator ROM metadata where cheap:
    title fallback from filename, file size, save path, last played, last save modified.
  - add emulator-specific curated art / manuals / metadata roots similar to native ROM metadata where practical.
  - support quick launch presets per emulator family (last played, favorites, recently used per core).
  - add missing-system guidance:
    if the required emulator binary is absent, show the exact expected filename and target directory before launch.
  - add save-management shortcuts for emulated ROMs:
    inspect save path, delete/reset save, maybe duplicate save for alternate playthroughs.
  - consider per-core settings profiles:
    region / speed / video mode / known boot flags if supported by the emulator frontend.
  - add archive-awareness if worthwhile:
    let the menu extract or stage common emulator ROM archives into cache before launch.
  - unify emulator file typing/extensions:
    `file_info.c` and browser extension tables are slightly inconsistent (`sfc` missing in one place).
  - longer-term: emulator library browser mode / shelves grouped by system, instead of treating emulator ROMs as generic files.

## Rank 3: Performance/Architecture
- **Evaluate Libdragon ULC WAV64 for background music** (high-value experiment; not implemented):
  - Current software MP3 decoding costs CPU; RSP-assisted ULC reportedly uses ~4% CPU / 5% RSP at 44.1 kHz stereo, but must be benchmarked in this menu.
  - Update pinned Libdragon/encoder on a branch; initialize WAV64 compression level 2; try ULC `.wav64` via the existing WAV64 BGM/playlist override path. Keep MP3 and VADPCM fallback.
  - Investigate separately whether synchronous playlist/SD work is starving `mixer_try_play()`; a codec switch alone cannot fix those stalls. Check WAV64 visualizer-wrapper safety and RSP contention.
  - Detailed approach, baselines and acceptance criteria: [ULC BGM performance investigation](./ulc_music.md).
  - It could help most without an Expansion Pak. With an MP3, the menu runs at 40 to 45 fps there in the emulator. Decoding takes 57% of the CPU time, and 40 ms of one frame that was 67 ms long.
- **Load the 3D view only when it is needed.** Without an Expansion Pak there is no 3D view, but its code is in memory all the same.
  - `dlopen` of libdragon loads a `.dso` file from the ROM. The functions of the ten files take 72 KB, launch scene included, and the loader takes 7 KB, so about 65 KB would be free on 4 MB. This is an estimate from the symbols of a build. Nothing has been built yet.
  - With 8 MB nothing is saved. The first time needs about 75 KB in one piece, and the symbol table for a moment.
  - Load it once and keep it: a call that still waits for the RDP must not lead into freed code.
  - Load it before a game starts, because the game is copied over the ROM while the launch scene runs.
  - A missing symbol or too little memory is an assert in libdragon, which stops the menu. Check the memory first, and test every function in the build.
  - `.dso` files are linked without `-flto`, so measure size and frame rate of the 3D view again.
- Firmware-assisted I/O prefetch hints for backgrounds/boxart/music.
- Menu decode queue improvements with explicit frame budget and hard audio priority.
- Persistent thumbnail + metadata warm caches with integrity/version checks.
- Background asset format pipeline:
  - preconverted display-native assets where practical.

## Rank 4: Advanced Firmware + Tooling
- Firmware event log ring buffer (reset cause, exceptions, save events, diagnostics).
- Expose diagnostics in menu:
  - voltage/temp trends and stability indicators.
- USB telemetry/debug stream while game is running for profiling.
- Crash breadcrumbs persisted by firmware and shown by menu on next boot.
- Metadata source stitching pipeline:
  - keep stable external IDs (e.g. TheGamesDB) in `metadata.ini` for safer future refreshes.
  - use those IDs to enrich release dates, publishers, player counts, and later manual/archive links.
  - prefer conservative matching + audit reports over aggressive one-shot mass rewrites.

## Rank 4.5: Manuals
- Find the games with a manual in the menu, for example a shelf "Read before you play" in Discover. The menu knows the names of all manuals already.
- A page with the controls as text for games without a scan.

## Libdragon Preview Branch Ideas
- Controller Pak: repair a damaged pak and keep the saves that are still whole. Now it can only be backed up and erased.
- Typography / localization:
  - expand `mkfont` usage beyond a single override font into curated language/font packs.
  - support larger glyph subsets, icon fonts, stronger outlines, and better regional coverage without recompiling.
  - consider bitmap/BMFont-based decorative theme fonts for headings while keeping body text practical.
- Audio:
  - move more menu music flows toward preview-era WAV64/XM64 tooling where stability or memory use benefits.
  - evaluate XM64-based lightweight menu themes / playlist scene packs loaded from SD.
  - revisit WAV64 handling with newer APIs where practical, especially around safer playback setup and future visualizer metering.
- Video / attract mode:
  - preview branch MPEG-1 support could enable title-card loops, playlist intro videos, or per-game attract clips.
  - lower priority than Controller Pak work, but high upside for showcase / kiosk-style presentation.
- Frame pacing / animation polish:
  - evaluate `display_get_delta_time()` and newer FPS reporting to smooth screensavers, visualizers, and motion-heavy UI.
- 3D / rendering experiments:
  - OpenGL support is interesting for a 3D shelf / carousel / showcase mode, but not a near-term ROI feature for core menu UX.

## Rank 5: Stretch / Experimental
- Controller hotkey bridge for return-to-menu (only if technically safe per game context).
- Runtime heartbeat hook from game to firmware (idle vs active precision).
- Local companion tool (USB) for playlist/metadata/session analytics editing.
- Live ROM patching system:
  - Download/manage patch packs (e.g., GoldenEye texture/quality mods) and apply at launch time.
  - Prefer non-destructive layered patching (base ROM kept untouched), with patch profile selection per game.
  - Feasibility note: viable for IPS/BPS/APS at launch in menu flow; true in-game/on-the-fly patching is much harder and likely not safe.

## Active Issues To Fix Alongside New Features
- Keep non-user-facing sidecar files hidden in browser (e.g. `*.datel.txt`).
- Ensure empty directories/playlists always allow immediate escape (`A/B` up one level).

## Pushing the N64 further

These experiments expand on the backlog above. Their order is a suggested starting point for exploration. The existing ranks still describe everyday menu priorities.

**First demo.** Scroll quickly through a library while music plays. Pause on a game and watch its box art turn into a gameplay clip. Open its manual, then press B to return to the same row, scroll position and selection. Launch the game. Every transition should respond immediately, even when the card is slow.

### Five experiments to try first

1. **Gameplay previews.** Start with one short, silent, locally supplied clip prepared offline. Try 160×120 at 15 fps inside the box-art panel. Keep the menu rendering independently and the soundtrack playing. Compare a simple stream of preconverted frames with MPEG-1 if the SDK supports it. Start only after selection settles. On movement, cancel pending work and discard stale frames. Missing, corrupt or late clips should leave the artwork usable. Reuse successful playback in attract mode.
2. **Predictive streaming.** Extend the existing box-art and background loaders. Prefetch one item ahead in the scroll direction, then test reversals and fast jumps. Give visible content and music priority. Compare useful cache hits, wasted reads and time to first correct image against prefetch disabled. Preserve a small navigation history so returning from details feels instantaneous.
3. **Animated interface.** Prototype one interruptible RDP transition from a grid tile into the details view. Reverse it with B halfway through. Drive motion from elapsed time. Try background crossfades, subtle parallax, particles and accent colors extracted from art offline. Test soundtrack crossfades separately to measure the cost of two decoders. Keep a simple fallback when memory runs low.
4. **Coordinated SC64 firmware and menu.** Measure what the existing two-level sector cache and bulk reads already buy. Pick one remaining bottleneck and compare a menu-only solution with a firmware-assisted prototype. Candidates include asynchronous asset reads, a filesystem index, cartridge-resident textures and speculative ROM staging. Document memory ownership, cancellation and the handoff to the loader. Verify the entire launched image after failed reads and byte-order changes. Keep stock firmware usable. Explore USB live theme reload and profiling.
5. **Physical console test rig.** Replay one scripted browse and launch sequence on the emulator and real SC64 hardware. Start with USB timing markers and captured video/audio, then investigate external controller input replay. Compare input-to-visible latency, frame pacing and audio gaps. Use a full test ROM for launch checks because the card-copy tool truncates ROMs. Compare the loaded bytes with the expected image after byte swapping and any intentional patches.

### Graphics and sound experiments

- Build a 3D shelf with rotating textured cartridges and boxes. Reuse the library in a virtual game room screensaver.
- Try a procedural aquarium, reflective surfaces, environment mapping, audio-reactive terrain, particles and selectable 3D music visualizers.
- Compare a high-resolution Expansion Pak mode with a smoother low-resolution mode. Record memory use and frame times on both. Profile CPU, RSP and RDP work before considering custom RSP microcode.

### Discovery and game history

- **Continue playing**, never launched, forgotten favorites, picks for a number of players and links to similar games are in the [Discover tab](../31_file_browser.md). Left to try: a year in review. Show the last game and save profile wherever resume is unavailable.
- Let users explore releases by month and year with contemporary artwork, manuals and historical notes. Handle missing dates explicitly.
- Try per-game save profiles and automatic versioned backups. Test restoration on disposable saves with interrupted writes, a full card and profile switches.
- A fact about the game while it loads was built and removed. Games take 1.5 s (12 MB), 2.7 s (32 MB) and 5 s (64 MB), too short to read one, and it made the start 50 ms slower.

### Runtime research

Start with an instrumented homebrew program. Determine what firmware alone can observe and which features require game cooperation. Explore session telemetry, launch-time mod profiles, game-specific achievements, a return-to-menu shortcut and an overlay. Document compatibility per game.

Treat save states and persistent suspend/resume as feasibility studies. Inventory CPU and coprocessor state, memory, pending DMA, peripheral state and save writes. Demonstrate repeatable recovery in a controlled program before making any compatibility claims.

### How to evaluate a prototype

Use the [existing emulator rig](../../.claude/skills/emulator-test/SKILL.md) for matched baseline and candidate runs. It already supports scripted input, seeded fuzzing, SD delays and failures, CPU sampling, audio capture and cartridge dumps. Keep the build SHA, card image, seed and script with each result.

- Compare cold and warm runs. Record median, p95 and worst frame time, input latency, SD commands, peak memory and heap growth after repeated transitions. Check audio captures as well as underrun counts because a buffer filled with silence can still reach the audio device on time.
- Isolate CPU throughput, RSP task time, RDP fill and overdraw, memory bandwidth, cartridge DMA, SD stalls and audio decode cost as needed. Use hardware for absolute timing and CPU/RSP overlap.
- Turn stable scenarios into repeatable regression checks. Let an optimization agent vary one thing at a time and retain before/after evidence. Reject a speedup that breaks input, audio, save recovery or launch integrity.

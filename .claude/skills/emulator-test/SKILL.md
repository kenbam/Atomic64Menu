---
name: emulator-test
description: Build the menu and run it headless in an emulator with scripted input. Use to verify a change, measure frame rate, audio gaps and SD reads, take screenshots, find slow functions, or soak the screensavers.
---

# Testing the menu in the emulator

Everything runs in WSL. `tools/emulator` holds the rig: gopher64 at a fixed commit, patched to take
scripted input, delay SD access, and log frames and audio. Work files go to `~/n64`, or `$RIG_HOME`.

## Setup

`tools/emulator/setup.sh` downloads and builds the emulator. The build has no network access.
It needs Rust, xvfb, SDL3 and Mesa's software Vulkan driver.

The menu needs an SDK built from the `libdragon` submodule's commit. Set `N64_INST` to it.

## Build and run

    make -j12 sc64 FLAGS=-DFEATURE_PERF_TRACE
    tools/emulator/run.sh output/sc64menu.n64 CARD_IMAGE tools/emulator/scripts/browse.txt ~/n64/out/browse

`FEATURE_PERF_TRACE` logs the heap every 5 seconds. Build on the Linux file system, `/mnt` is slow.

`run.sh` prints one line per segment: frame rate, frame times, audio gaps, SD reads and writes.
The output folder has the log, the sound as `audio.wav`, and the screenshots.

Settings go at the end of the command as `NAME=VALUE`:

- `RIG_PROFILE=1` samples the CPU. Read it with `cpu_profile.py segments` or `cpu_profile.py slow`.
- `RIG_SD_READ_US` and `RIG_SD_WRITE_US` set the time per SD command, 700 and 3000 by default.
- `RIG_SD_SPIKE_EVERY=N` makes every Nth SD command take `RIG_SD_SPIKE_US`.
- `RIG_SD_FAIL_EVERY=N` makes every Nth SD command fail.
- `RIG_DUMP_CART=1` writes the cartridge memory to `cart.bin` at the end, to compare with the ROM that was launched.
- `RIG_RENDER_THREADS` is 8 by default. It only changes how long a run takes.
- `RIG_CONTROLLERS=N` connects N controllers without paks. The script puts the paks in.
- `RIG_CARD_STATE=FILE` keeps the writes to the card for the next run, as after a game or a power cut.
- `RIG_EMULATOR` is another copy of the emulator in `$RIG_HOME`, set before the command.
- `RIG_TIMEOUT` is the limit in real seconds, set before the command. The emulator can be slower than the console.

## Scripts

One command per line. Times are in fields, 60 per second.

    wait 60             press D 4 8         (hold 4 fields, release 8)
    mark NAME           press CL+Z          (starts a segment)
    shot NAME           repeat 3 ... end
    fuzz SEED 600 START (random buttons, never START)
    pak 1 FILE          (a pak from the output folder, or none, or rumble)
    pakfail 50          (every 50th pak command fails, 0 for none)
    quit

`press R` is the d-pad. The R button is `RT`.

## Controller Paks

`make_pak.py` makes a pak with saves, adds one like a game does, or lists them. A pak can have 1 to 62 banks.
At the end of the run, what is on each pak is in `pak1.bin` to `pak4.bin` in the output folder.
`scripts/pak.txt` goes through the pak screens:

    tools/emulator/make_pak.py ~/n64/out/pak/a.pak "MARIO KART 64:60" "HEXEN:20" "TUROK:7"
    tools/emulator/make_pak.py ~/n64/out/pak/b.pak --banks 4 "QUAKE:150" "GAUNTLET:9"
    tools/emulator/run.sh ROM CARD_IMAGE tools/emulator/scripts/pak.txt ~/n64/out/pak RIG_CONTROLLERS=2

To test a virtual pak, launch the game in one run with `RIG_CARD_STATE`, change `pak1.bin` with
`make_pak.py --add`, and put it in at the start of the next run. `card_state.py` makes a card image from the state.

## Card images

The image is never changed, writes stay in memory. `copy_card.py D: B:/card.img` copies a real card
on Windows, without writing to it. ROMs are cut short, so games can be opened but not started.

## Limits

- Real cards stall. `RIG_SD_SPIKE_EVERY=3 RIG_SD_SPIKE_US=20000` is close to a slow one.
- The last line of a screenshot shows memory past the picture. The menu does not draw it.
- SD times are estimates. Compare two builds, do not trust the absolute numbers.
- The RSP runs each task at once, so timing bugs between the CPU and the RSP do not show up.
- One emulator uses up to 2 GB of memory. Do not run several next to other heavy programs.

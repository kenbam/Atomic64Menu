---
name: emulator-test
description: Build the menu and run it headless in an emulator with scripted input. Use to verify a change, measure frame rate, audio gaps and SD reads, take screenshots, find slow functions, or soak the screensavers.
---

# Testing the menu in the emulator

Everything runs in WSL. `tools/emulator` holds the rig: gopher64 at a fixed commit, patched to take
scripted input, delay SD access, and log frames and audio. Work files go to `~/n64`, or `$RIG_HOME`.

A change that somebody can see needs pictures of every screen and state, in all looks, for `.claude/agents/review-design.md` before it is merged.

## Setup

`tools/emulator/setup.sh` downloads and builds the emulator. The build has no network access.
It needs Rust, xvfb, SDL3 and Mesa's software Vulkan driver.

The menu needs an SDK built from the commit of the RDK submodule (the folder `libdragon`). Set `N64_INST` to it.

## Build and run

    make -j12 sc64 FLAGS=-DFEATURE_PERF_TRACE
    tools/emulator/run.sh output/sc64menu.n64 CARD_IMAGE tools/emulator/scripts/browse.txt ~/n64/out/browse

`FEATURE_PERF_TRACE` logs the heap every 5 seconds. Build on the Linux file system, `/mnt` is slow.

Discover, the screensaver and `L` choose other games in each run. The `seed` in the `HEAP` lines is where they began. A build with
`FLAGS="-DFEATURE_PERF_TRACE -DTEST_SEED=N"` chooses the same as the run with that seed. After a change to the code, the same seed can still put things in other
places in the memory, so try more than one.

`run.sh` prints one line per segment: frame rate, frame times, audio gaps, SD reads and writes.
The output folder has the log, the sound as `audio.wav`, and the screenshots.

A release build shows a crash only on the screen, the log says nothing. `run.sh` therefore adds a shot before each `quit`, `reset` and
`menu` of the script, and `crash_screen.py` reads the text of every shot. With a crash screen of RDK in one, the run ends with
exit 3 and a line such as `CRASH SCREEN at shot p1: NULL pointer dereference (read) exception at PC:800713C0 in look_text (...)`.
Buttons turn the pages of a crash screen, and only page 1 has the PC and the function. If no shot has it, add one soon after the place of the crash.
`crash_screen.py PICTURE...` prints the whole text. An emulator that was started without `run.sh` or `farm emu` has no such check, so run
`crash_screen.py --script SCRIPT` before it and `crash_screen.py --run OUT_DIR` after it, with the script as `OUT_DIR/script.txt`.
A console that hangs without a crash screen isn't found.

Two builds of the emulator can draw the same screen differently, so a comparison needs pictures from the same one. `run.sh` writes the name and
SHA-256 to `emulator.txt` and into each PNG. `compare_pictures.py A B` compares two pictures or folders and stops with exit 2 if the emulators differ
or one isn't known. Another comparison of pictures starts with `compare_pictures.py --check A B || exit`. For older pictures, add
`--emulator NAME` with the emulator that made them.

Settings go at the end of the command as `NAME=VALUE`:

- `RIG_PROFILE=1` samples the CPU. Read it with `cpu_profile.py segments` or `cpu_profile.py slow`.
- `RIG_CACHE_LINES=MS` with that writes which code runs from there on for 100 ms. `cache_lines.py` shows what misses the instruction cache, see `src/hot_code.ld`.
- `RIG_SD_READ_US` and `RIG_SD_WRITE_US` set the time per SD command, 700 and 3000 by default.
- `RIG_SD_SPIKE_EVERY=N` makes every Nth SD command take `RIG_SD_SPIKE_US`.
- `RIG_SD_FAIL_EVERY=N` makes every Nth SD command fail.
- `RIG_SD_DEAD_FROM=N` makes every SD command from the Nth on fail, or only `RIG_SD_DEAD_COUNT` of them.
- `RIG_CARD_OUT=1` starts without a card in the slot.
- `RIG_DUMP_CART=1` writes the cartridge memory to `cart.bin` at the end, to compare with the ROM that was launched.
- `RIG_REAL_MEMSIZE=1` stores the memory size only when the game's own IPL3 does. Set it for games started with cheats.
- `RIG_FILL=1` with that fills the upper 4 MB with 0xA5 when a game starts. What is still 0xA5 in a `dump` later is memory the game leaves alone.
- `RIG_RENDER_THREADS` is 8 by default. It only changes how long a run takes.
- `RIG_VULKAN` is the Vulkan driver file, set before the command. It is the software renderer by default. A graphics card is faster.
- `RIG_CONTROLLERS=N` connects N controllers without paks. The script puts the paks in.
  `controllers N` in a script pulls some out or plugs them in. `events.log` has a line `PAK` for each command to a pak, with who sent it, the game
  (while the watch of the panel is set) or the menu, and a line `JOYBUS` with the 64 bytes for each new kind of controller transfer.
- `RIG_MENU=FILE` is what the bootloader loads from the card, if the ROM of the run is not the menu alone. A program can read and write the cartridge memory
  during a run through a file `request`, see `answer_request` in `testrig.rs`.
- `RIG_CARD_STATE=FILE` keeps the writes to the card for the next run, as after a game or a power cut.
- `RIG_WRITEBACK_MS` is the time from the last change of a save until the SC64 has written it to the card, 1000 by default.
- `RIG_EMULATOR` is another copy of the emulator in `$RIG_HOME`, set before the command.
- `RIG_TIMEOUT` is the limit in real seconds, set before the command. The emulator can be slower than the console.
- `RIG_4MB=1` before the command runs without an Expansion Pak. Do this before each release: a console without one has about 300 KB to spare.

## Scripts

One command per line. Times are in fields, 60 per second.

    wait 60             press D 4 8         (hold 4 fields, release 8)
    mark NAME           press CL+Z          (starts a segment)
    shot NAME           repeat 3 ... end
    record NAME 2       (a picture every 2 fields, until a record without a name)
    fuzz SEED 600 START (random buttons, never START)
    mem 8018EDEC 8      (logs memory as the CPU sees it)
    poke 80000358 00    (writes one byte)
    dump NAME           (writes all of the RDRAM to NAME.ram)
    draw 0              (leaves out drawing until draw 1, much faster, but it hangs Paper Mario and Majora's Mask)
    reset               (presses the reset button, which restarts a game that is running)
    menu                (the same, but back to the menu)
    pak 1 FILE          (a pak from the output folder, or none, or rumble)
    pakfail 50          (every 50th pak command fails, 0 for none)
    card dead 300       (every SD command fails for 300 fields, without a number until `card ok`)
    card out            (pull the card. After `card in` it only works again once it is initialized, as on the SC64)
    quit

`press R` is the d-pad. The R button is `RT`. `X80` and `Y-80` are the stick, as in `press X40+Y-20 60 0`, and `SU`, `SD`, `SL` and `SR` push it all the way, also with buttons: `press SU+A 30`.

Don't use 1080 Snowboarding for `reset` or `menu`: the screen stays black after it, also without failing reads. AeroFighters Assault works.

## Sound

Two things about the audio output are different on a console, and gopher64 shows neither:

- An odd divider (`AI_DACRATE` + 1) plays like the next even one. 915 plays like 916, 1103 like 1104, 1527 like 1528. gopher64 plays
  the odd one exactly. A program that counts on the odd rate drifts by about 0.1 %, a frame of sound every 15 to 25 seconds. Measured
  on an NTSC console with 915, 917, 1101, 1103, 1105, 1485, 1523, 1525 and 1527, with bit clock dividers of 8, 12, 13 and 16.
  Use even dividers, so an odd number in the register.
- The bit clock divider (`AI_BITRATE` + 1) must be at most the divider / 66, and at most 16. With a slower bit clock the output
  stands still and the sound buffers are never done.

## Memory

A pass here does not show that a large allocation works on the console. See "Memory in small pieces" in the console-test skill.

## Reads in the background

A read from the card fills its memory with 0xDB at first. The data comes when the command is done and the menu asked for the
state. The log has a line `SC64 IGNORED` for each register that was written while a command ran. That is always a bug.

## Cheats

The log has a line for each exception that a game should not cause (`EXC`), with the code, and for each
change of WatchLo (`WATCHLO`). Code 23 is the watch the cheat engine sets on the exception vector. Expect one
for each time a game writes its vectors. Codes 4 and 5 are address errors and mean a crash. To see that the
cheats keep running, add a code for an unused byte such as `80000358 005A`, `poke` it to 0, and `mem` it later.

Two things stopped a console and not the emulator, so the patch adds them: a `cache` instruction with an address that is not a multiple
of 4 is an address error, and a watch exception inside an exception handler comes after the `eret`. Run `setup.sh` again to get them.
There can be more of the kind, so run `tests/console/cheats` on a console too, see the cheat-files skill.

After a change to `cheat_engine.S`, `python3 tools/cheats/check_handler.py MENU_ROM ROMS OUT` starts the games that check the memory
behind the exception vectors, without cheats and with one that changes nothing. Look at the pictures too: Banjo-Kazooie only
loses its 3D when a word is wrong. If a game stops or looks broken with any cheat, search its code for reads from 0x130 to 0x300
and add the word to `src/boot/ipl3_words.h`.

`RIG_LOW_READS=1` logs which words below 0x400 a game reads, one `LOWREAD` line for each place in its code. The test turns it on
and reports every word below 0x320 that a game reads and that is different with a cheat. A game that starts with cheats is 27 frames earlier,
because the IPL3 doesn't initialize the memory. The test lines both runs up. Skipping the drawing (`draw 0`) changes what a game
shows if it copies its screen, as Yoshi's Story and Banjo-Kazooie do.

The spare copy of the cheats only lasts until the game uses the RSP, so that tool can't test getting them back. For this, build
a menu where `cheat_patcher` skips the `bal copy_code` that puts the cheats at `engine_address`. The tool has to pass anyway.

## The panel in a game

`panel_test.py` tests it with whole games, see the in-game-panel skill. When the panel closes, the log has
`PANEL changed bytes=0`. Anything else means that the game's memory or registers were not put back.
Exit to menu starts the menu directly, without the bootloader of the SC64.

## Memory without and with an Expansion Pak

`scripts/game_pages.txt` goes through Discover to Playtime, opens games 1, 2, 4, 7 and 8 there. Each page needs its text, the facts on the
right and the box art. `largest` in the `HEAP` lines is what one `malloc` gets:

    RIG_4MB=1 tools/emulator/run.sh ROM CARD_IMAGE tools/emulator/scripts/game_pages.txt ~/n64/out/pages
    grep HEAP ~/n64/out/pages/stdout.txt

`memory_test.sh` goes through a grid of covers, turns the pages of a manual, visits all tabs, the page of a game and its
manual in one run, and deletes, erases and restores Controller Paks. It fails when a cover, a page or a change is missing, or after an error.
It does these four parts with 4 MB and then with 8 MB, each takes some minutes, and only the last line, `MEMORY TEST PASSED`, says that it passed. Run it before each release and after raising `MEMORY_LIMIT`.
To compare two versions, use the KB in all of `manual` and `tour`. Those of `grid` differ by 20 KB between runs, as covers come and go. The largest piece depends on where the last things were allocated, and
`largest` in the log also on whether malloc has made the heap larger just before.
It needs a build with `FLAGS=-DFEATURE_PERF_TRACE`, and mtools. The test makes a copy of the card with the longest list of games that loads without
an Expansion Pak (`LIST_MAX_4MB`), less the 34 KB that the test build takes, and music plays: with a short list or without music, a manual that needs more memory passes. The card has
`menu/music/menu.mp3`, a list, `start_on=1` in `menu/config.ini`, all games in the second folder of the list, with their covers,
and two games have a manual in the new format, a file in `menu/manuals`: the last game there, and the one that was played last,
which Discover shows first:

    tools/emulator/memory_test.sh ROM CARD_IMAGE ~/n64/out/memory

## Controller Paks

`make_pak.py` makes a pak with saves, adds one like a game does, or lists them. A pak can have 1 to 62 banks.
At the end of the run, what is on each pak is in `pak1.bin` to `pak4.bin` in the output folder.
`scripts/pak.txt` goes through the pak screens:

    tools/emulator/make_pak.py ~/n64/out/pak/a.pak "MARIO KART 64:60" "HEXEN:20" "TUROK:7"
    tools/emulator/make_pak.py ~/n64/out/pak/b.pak --banks 4 "QUAKE:150" "GAUNTLET:9"
    tools/emulator/run.sh ROM CARD_IMAGE tools/emulator/scripts/pak.txt ~/n64/out/pak RIG_CONTROLLERS=2

`RIG_PAK_LOG=1` logs every command to a pak, with the controller and the address. The menu may not write to a formatted pak by itself. To check that, start it with
one in each controller, and expect no lines from `grep` and the same files as before:

    tools/emulator/run.sh ROM CARD_IMAGE SCRIPT OUT_DIR RIG_CONTROLLERS=4 RIG_PAK_LOG=1
    grep -a "^PAKCMD . write" OUT_DIR/stdout.txt; cmp OUT_DIR/a.pak OUT_DIR/pak1.bin

A pak without an ID that is right gets 2 writes below 8000 and 4 from there on, and has the same contents after them. `tests/host/run.sh pak_detect` tests the
rest on the computer: damaged IDs, paks without banks, the Transfer Pak, errors, and a pak that is pulled out at any step.
`tests/host/run.sh paks` pulls the pak out or presses RESET while the menu starts a virtual pak, ends it, backs up, erases and restores, for 16 kinds of paks with each
bank selected. It leaves out some of the commands between, and `ALL_STEPS=1` doesn't.

To test a virtual pak, launch the game in one run with `RIG_CARD_STATE`, change `pak1.bin` with
`make_pak.py --add`, and put it in at the start of the next run. `card_state.py` makes a card image from the state.

## Drawing

`FLAGS="-DFEATURE_PERF_TRACE -DCANVAS_CHECK"` builds a slow menu that draws every frame a second time in full and
compares. After a random run (`fuzz`), the log must have `CANVAS frame` lines and no `CANVAS wrong`. `RIG_CHECK=canvas` makes `run.sh` fail otherwise.
It needs 8 MB. `-DCANVAS_WITHOUT_BACKGROUND` checks how a 4 MB console draws the background.

The RDP of a console stops, or draws something else, where the emulator shows the right picture. After a change to a drawing
function, build with `make sc64 FLAGS=-DFEATURE_PERF_TRACE RDP_CHECK=1` and go through the menu in every look, with a game started and a `fuzz`.
RDK's validator then reads every command. The log must have the line `RDP_CHECK is on` and no `RDPQ_VALIDATION`.
`RIG_CHECK=rdp` makes `run.sh` fail otherwise. Without it, `run.sh` still fails for every such line, for a crash in the log or on the screen, for a log that is empty or cut off, and for a build with one of the two checks whose log doesn't have its line (`check_log.py`). Only `RDP_CHECK=1` puts our validator in, `-DRDP_CHECK` in `FLAGS` reports what is fine. These files go to `build/rdp_check`. The menu stops at a command that would stop
the console. One check is that the scissor begins at 0 in copy mode: with a left edge of 5, a copy hung a console at once. Other edges weren't measured.
`rdpq_debug.patch` replaces the same kind of check for fill mode. The pixels of a console were right with every scissor from 8 to 23, but not
for a rectangle that begins left of the scissor. Open the pictures on the page of a game and a manual too. `LIBDRAGON_DIR` is the source of RDK, the submodule by default.
After a change to `mp3_filter.c` or `rsp_mp3.S`, build with `FLAGS="-DFEATURE_PERF_TRACE -DMP3_CHECK"` and play songs in mono and stereo, with 32, 44.1 and 48 kHz, for example
the `l3-*.bit` files in `src/libs/minimp3/vectors`, renamed to `.mp3`. Every sample of the RSP is compared with minimp3 then. The menu stops at a difference of more than 4, and the log
has a line `MP3 check` for every 500 pieces. The host suite only tests the window and the values, because it can't run RSP code.
The emulator accepts commands and memory that a console hangs on. To check them, with a build that has `-DTEST_NO_START` in `FLAGS`:

    tools/emulator/run.sh ROM CARD_IMAGE SCRIPT OUT_DIR $(tools/emulator/rdp_vars.sh build/menu.elf)

`rdp_test.sh ROM ELF CARD_IMAGE OUT_DIR` does that for the tour, a grid and a manual, at normal speed and with a slow RDP. It has to pass before a release
and after every change to drawing, to RDK, or to `src/libdragon`.
`rdpcheck.rs` reads every command and hashes what it points to: when the RDP is sent there, and again at the end of the frame. It reports
memory that changed or was freed too early, wrong addresses and sizes, missing syncs, and commands that are known to hang the RDP. With `RIG_RDP=1`, BUSY goes off before a SYNC_FULL is done, as on
a console, and commands that come before its end are reported: they can hang the RDP. `RIG_RDP_SLOW=8`
makes the RDP slower, which gives such faults more time. A fault is a line `RDPCHECK` in the log, and `run.sh` fails. Commands of a game are checked too,
and games do such things, so start none: with `TEST_NO_START` a game loads and then the menu goes on.
`dynamic.bin` has the commands that were not in blocks, with `RIG_RDP_ALL=1` all of them.
`wander.py SEED MINUTES` writes a script that uses the menu like a person: with pauses, the stick, games, manuals, players, looks and the screensaver.
Look at its pictures. A script that opens the wrong page tests nothing, and its log doesn't tell.
To test what happens when the memory for a frame runs out, add `-DBLOCKS_MAX=1`.
That only takes the blocks after the first one away. When the menu draws without blocks by itself, a trace build logs `CANVAS draws directly` and why,
and every few seconds how many frames that were. With 8 MB the run fails when it is more than 10 %.

## Flashing

Fast flashing of a large area can cause seizures. Record every field for 11 seconds and check the pictures:

    record NAME 1
    wait 660
    record -

    tools/emulator/check_flashing.py OUT_DIR

What follows the music needs the worst case, a loud beat a little faster than three times a second. Put this on the card as `/menu/music/menu.mp3`:

    ffmpeg -f lavfi -i "aevalsrc='0.95*sin(2*PI*60*t)*lt(mod(t,0.29),0.1)':s=44100:d=29" -ac 2 beat.mp3

## Card images

The image is never changed, writes stay in memory. `copy_card.py D: B:/card.img` copies a real card
on Windows, without writing to it. ROMs are cut short, so games can be opened but not started.

## Every game of a card

`library_test.py MENU_ROM OUT_DIR CARD_FOLDER` starts each ROM through the menu, compares the cartridge memory with the
file and takes pictures. `--mods` starts mods instead, `--clips` records previews. It takes hours and continues where it stopped.
A game that shows one plain color may just be slow to start: look at its pictures before calling it broken.

## Limits

- Real cards stall. `RIG_SD_SPIKE_EVERY=3 RIG_SD_SPIKE_US=20000` is close to a slow one.
- There is no 64DD. A disk can be checked up to its start: what is loaded, and the commands sent to the cartridge.
- About half of the screenshots are one line too high, and their last line shows memory past the picture. The menu does not draw it.
  Only compare two screenshots with the same shift.
- SD times are estimates. Compare two builds, do not trust the absolute numbers.
- The RSP runs each task at once, so timing bugs between the CPU and the RSP do not show up.
- One emulator uses up to 2 GB of memory. Do not run several next to other heavy programs.

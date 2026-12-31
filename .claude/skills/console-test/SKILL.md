---
name: console-test
description: Run a test build on a real N64 with an SC64 on USB, press buttons by script, take pictures, and measure the frame rate, CPU and RDP. Use for anything about speed, because the emulator does not know what the RDP costs.
---

# Testing the menu on a console

The SC64 is connected with USB, and the N64 is on a plug that a command can switch.

    export SC64_DEPLOYER=...            # version 2.20.2 or later
    export CONSOLE_POWER="... {}"       # {} becomes ON or OFF
    make -j12 sc64 FLAGS=-DFEATURE_PERF_TRACE
    tools/console/console.py test output/sc64menu.n64 SCRIPT OUT_DIR

The build runs from the memory of the SC64. The menu on the SD card stays as it is.
Scripts have `press`, `wait`, `mark`, `shot` and `repeat`, as in the emulator-test skill. Put `shot` last,
because sending a picture stops the menu for a moment.

Two more steps only work here:

    open /N64 - USA/GoldenEye 007 (USA).z64
    wait 300
    expect LOAD_ROM

`open` opens the page of a game by its path, only from a tab. `expect` checks which view is open. If a message or another page is on
the screen, or the game is missing, the script ends there with a line `NOT VALID` and exit code 3. The page opens one frame after `open`,
so put a `wait` between the two. The names of the views are those in the `SEG` lines, such as `BROWSER`, `ERROR`, `3D` and `3D_CLOSE`.

`open` also opens games for the emulators. `start /folder/game.smc` presses `A`, but only if `open` opened the page of exactly this game and
no button was pressed since. It prints `START` with the path and the button that it pressed, such as `[Play with mod]`. A test build without `CARD_WRITES=1` stops before the game starts, as always.

Build with `-DTEST_DEFAULT_SETTINGS` for the same start whatever `config.ini` says, and `-DTEST_LOOK=N` for a look, the grid and the
Files tab. The file on the card stays as it is. Start the script with `wait 500` and `expect BROWSER`.

Each `mark` ends a segment and prints a line:

    SEG scroll  fps=31.0 frames=160 late=160 max=37.9ms cpu=32.1ms rdp=30.0ms pipe=32.5ms underruns=0 views DISCOVER:160

`views` are the screens that drew it, with their frames: they tell whether the script was where you think. In front of each segment
the test takes a picture with the name of the segment, and waits 60 frames, which count for no segment. So the picture of the next
`mark` is the end of the one before. End a script with a last `mark`, and look at the pictures before you believe a number.

`underruns` counts the gaps in the music since the last segment was printed, also while the picture was taken. At the end of the script comes
`TOTAL underruns=0`, with those since boot. Any other number is a gap that
one can hear, and `console.py` ends with exit code 4. Find the cause before you believe the run.

`cpu` is the time from the start of a frame to the end of its work, with waiting for the RSP and the card.
`rdp` is how long the RDP had commands. Both have to stay under 16.6 ms for 60 fps.

At 640x480 in 16 bit, one full screen costs about 1.1 ms to fill and 8 ms to copy a picture. Blending
two thirds of it costs 7 ms, and a page of text 8 ms.

The first `mark` after a song was loaded also has a line `SONG` with its file and format. An MP3 costs more time than most WAV64, so compare
only runs with the same song. `song /menu/music/heavy.mp3` plays another one from the card, and changes no setting. The owner's `config.ini` can name another one than the default.

After it comes a line `STEPS` with the mean time of each step per frame. Frames of more than 21 ms are listed at the end of
the segment, with their steps and what reading the card took:

    LONG 46.8ms: build=1.6 page_settings=44.0 | card 0 reads 0.0ms, longest 0.0ms

Each segment has a line for every real controller, like `PAD 1 buttons 0010 at 21340 ms, stick 3 1`: all buttons that were down
(`joypad_buttons_t.raw`), when the first one was, and how far the stick was from the center. A script may then have run in a menu
that this press opened, so `console.py` ends with `NOT VALID` and exit code 3. Measure again after that.
What is down from the start does nothing in the menu and is not in this line, until it is released.

The names come from `remote_end_step`. Add calls to split a step further. A step that is slow without
reads is often FatFs searching a big folder. `sound` and `usb` also contain waiting for the next frame.

A script to measure with has no `shot`. Sending the picture stops the menu for 0.3 s, and `fps` counts that: a segment
of 150 frames says 52 where the menu ran at 60. If there is one anyway, compare `late`. The lines after a shot also get lost often.
Keep it below 100 steps with `repeat` counted out.

## Memory in small pieces

A large allocation can fail while much memory is free, because it is in small pieces. The emulator can pass where the console fails: opening
a manual after the grid worked there every time, and on the console it had 780 KB free but no piece over 59 KB.
A change to a screen that needs large pieces is only tested by a run on the console that visits other screens first, or by a
test build that prints the largest free piece, found with `memory_is_free()`. The `HEAP` lines show only the total.

## Failed reads

A test build prints each failed read of the card, and `sector_cache.c` tries three times:

    CARD read of 16 at 81920 to 0x80123450 failed: 02000015

The last number is `error_type_t` and the error of its type, see `cfg.c` and `sd.h` in the firmware of the SC64. Search every
log for `CARD `.

## When the console goes silent

Silence over USB is no proof of a hang: the test tool may have stopped listening, or a message was lost.
A build with `FEATURE_PERF_TRACE` writes a heartbeat into the memory of the SC64 once per second. Stop the
listener, then read it twice, a few seconds apart. This works without help of the N64:

    sc64deployer dump 0x033FF000 32 beat.bin

It has eight numbers: `BEAT`, beats, fields, main loops, the number of the screen, audio underruns, and the status
registers of the RSP and the RDP. If the main loops go on, the menu runs. If only the fields go on, the menu hangs
and interrupts still work. `FLAGS="-DNDEBUG -DFEATURE_HEARTBEAT"` adds only the heartbeat to a release build.
It stops when a game is loaded, because the memory belongs to the game then.

## After a crash

A menu built with `FLAGS="-DNDEBUG -DFEATURE_CRASH_DUMP"` copies the whole memory of the console into the SC64 before the crash screen appears. Read it while
that screen is on, because the next menu puts covers there:

    tools/console/crash_dump.py read crash.bin
    NM=mips64-elf-nm tools/console/crash_dump.py show crash.bin menu.elf

It needs the `menu.elf` of exactly this build, so keep that when you install one. The copy has settings and file names from the card: never publish it.

The script steps of a test build press buttons behind `pad.c`. The timer there, which reads the controllers inside other work, then sees no change at all.
To test it, add the presses in `note_change()`.

## Rules

- `console.py` marks the ROM, and a test build then drops all writes to the card and to the settings of the SC64, refuses to write to a Controller Pak,
  and stops before a game would start. Only set `CARD_WRITES=1` for a test
  of saving that uses its own files.
- Never write the firmware of the SC64. Ask first before changing files on its card.
- On the owner's card, a script must not count on the place of anything in a menu or a list. One that counted two rows to **Music** opened
  a game there, and after a game the menu starts in the folder of that game. Open the page with `open`. Press `A` only on a page that
  `expect` has checked first.
- Don't start games from the card. It adds to the owner's play time and history. If a test needs a start, save
  `/menu/playtime.ini` and `/menu/history.ini` first and put them back afterwards.
- Run a new script in the emulator first and look at every picture: one pressed `A` in a 3D view that was still open, and started a game.
- Back up a Controller Pak before a test writes to it.
- `--reboot` of sc64deployer does nothing while a test build runs. Switch the power instead.
- Git Bash turns `/menu/x` into a Windows path. Set `MSYS_NO_PATHCONV=1` before `sc64deployer sd`.
- A test of the screensaver has to start from a tab. Look at the pictures to see that it really came on.

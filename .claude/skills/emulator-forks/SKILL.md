---
name: emulator-forks
description: Bring a change from one of our emulator forks (NES, SNES, Sega) into the package of the menu. Use after merging into a fork, before a release, and when an emulator is added or replaced.
---

# Emulator forks

The menu ships our own forks, never the original releases:

| Systems | Fork | Branch |
| --- | --- | --- |
| NES, Atomic64 NES (was neon64v2, still that name in `sources.json`) | https://github.com/kenbam/Atomic64NES | `master` |
| SNES | https://github.com/kenbam/n64-snes | `main` |
| Master System, Game Gear, SG-1000 | https://github.com/kenbam/smsPlus64 | `main` |
| Genesis, not a fork | https://github.com/kenbam/Atomic64Genesis | `main` |

Press F Ultra (Channel F) is the original. There is no fork of it.

`python tools/emulators/check_forks.py` says which fork is ahead of the package. Run it before every release.

## After a merge into a fork
1. Push the fork first. The package can only use a commit that is on its default branch on GitHub.
2. Put the full commit and its date into `tools/emulators/sources.json`.
3. Put the same commit into the table in `docs/90_projects_used.md`. `tests/host/test_projects_used.py` compares them.
4. When the build is tested and on the card, replace the download on its GitHub page: `python tools/emulators/rolling.py NAME FILE "what is new"`. It needs no release of the menu.
5. For a release of the menu, run `get.py`, `build.sh` and `make_zip.py` as in `docs/99_developer_guide.md`. The last one writes `tools/setup/emulators.json`, which knows our older versions, so that the setup tool replaces them.
6. Start a game with an old save on each changed emulator.
7. Put the emulators into the downloads with `tools/setup/make_zip.py`, see "A release" in `docs/99_developer_guide.md`. `emulators-source.zip` goes into the same release, because the GPL wants the source next to the program.
8. Links in the docs, the setup and the menu go to our fork. The credit goes to the original authors, with a link to their project.

## Where the Genesis player spends its time

Measure on a console. The emulator shows the direction, but it hid a millisecond of waiting for the controllers in each picture left out.

- `w/gens/prof1.sh` builds a self-playing player with a timer interrupt that counts where the program is. Run it with `n64.py genesis ROM OUT 85`, then `prof.py NM OUT/print.bin` (functions) and `profgrp.py` (areas).
- With `PROF_MADE=1` and `N64_MORE=1` the counts cover the translated 68000 code, and the code and its blocks come back in `more.bin`: `profmade.py`, `hotdis.sh`.
- `count68.py GAMES` lists where the 68000 falls back to the interpreter, by address and opcode. Games of 4 MB don't fit.
- The player handles the cartridge bus and the screen's interrupt itself. `dma_wait()` of the library hangs in it, and a timer interrupt needs the check in `profpatch.sh`.
- Timings of single games in the emulator move by several percent from one build to the next, because translated blocks land elsewhere in the cache. Judge by ten games or more, and by pictures left out on the console. 33 other layouts of variables and functions gave 1 % at best.
- A function in `n64/code_order.ld` that grows past its place stops the link. Make it smaller or move the new part out.
- One build is one throw of the dice. `fair.sh GAMES` builds each version with four random placements of the translated code and averages them, `faircon.sh GAMES` measures the same builds on the console. Compare versions only: these builds waste room for code and run slower than the real one.
- A single run of two builds lied by a factor of four: 39.8 % to 25.6 % in OutRunners, where four placements gave 3 %. Even a change of the drawing alone moves the translated code, because its making depends on the time left in a frame.
- A game that leaves out pictures while its frames take less than 16.7 ms isn't slow: look at the cells a picture draws (`cellmk.sh NAME`, the line with CELLS). More than 900 new ones and the picture is left out. That was Road Rash 3.
- After a change to `picture.c` run `pichash.sh "GAMES" [OLD]`: both builds draw every picture, and the finished ones have to be the same.
- `placecon4.sh` tests keeping a place, going back and continuing on the console with a 4 MB game. It leaves the owner's places alone.
- Look at how often the room for translated code is emptied (`clears`, counted by `clr.sh`) before anything else. In a game of 4 MB that decided more than the quality of the code: Virtua Fighter 2 left out 15.9 % of its pictures with 320 KB and 3.2 % with 512 KB.
- After a change to the translator run `chk68.sh NAME 12000` with `FRAMES=50000`: random programs, each block against m64k. It doesn't cover blocks that jump to each other, so a build of `fair.sh` and a run of 20000 frames (`long1.sh`) belong to it. A branch reaches 32768 instructions, and a short run never gets that far.
- Before a release: `sp14.sh` (34 games have to stay the same, `OLD=` the commit to compare with), then `library.sh ROM NEW OLD` for all games.
- A speedup counts only if the console shows it. In January 2027 three looked 5 to 7 % faster in the emulator, and made Virtua Fighter 2 worse on a console. `faircon3.sh` (left-out pictures, 100 s a run) needs two runs of each build: Lotus Turbo Challenge varies from 11 to 17 % by itself.
- The time of the RDP in the emulator is wrong. `partmk.sh NAME` and `partcon.sh "BUILDS" GAMES` print the parts of a picture's time on the console. To see what a part costs, leave it out in a test build.
- New code and variables move everything behind them, and OutRunners lost 5 % by that. Put them last with `LAST` and `LAST_DATA` in `n64/picture.c`. `symd.sh BUILD BUILD` lists what moved.
- `pichash.sh "GAMES"` proves that the finished pictures are the same, `quick.sh "GAMES"` that the state of the games is.
- The translator of the 68000 is checked against m64k with random programs by `check68.sh` in the private lab `emulation/genesis/proof`.
- The save test needs a long `screensaver_wait_seconds` in its copy of the settings (`gensave4.sh`): a screensaver after 5 seconds hid the page of the game.
- `looks.sh "GAMES" OUT.png` shows what the self-playing player has on the screen. Look before you make a game faster: the slow part of Red Zone was a briefing, and that of NFL Quarterback Club its title screen.
- `pf15.sh NAME "GAMES" FROM` and `profcon.sh NAME "GAMES" SECONDS` profile on the console without the time spent waiting for the next picture. `pf16.sh` counts in the translated code. Time of a trap shows up at the instruction behind the access.
- `clears.sh NAME "GAMES"` prints when and why the room for translated code is emptied.
- `auto.h` keeps Contra's lives up by writing to the work RAM. Do that by the name of the game only: in Lotus II the place was code.

## Does a Genesis game look right

The Genesis lab also exists on the z440, in `~/n64/zlab`, so that the PC can stay free. It gives the same numbers as the PC. The scripts are in `w/gens/z440`. `ROM` numbers are those of `w/gens/names.txt`.

- `sync.sh` copies the working copy there. `rel.sh NAME` in `zlab/ref` makes a shipping build. `z.sh SCRIPT ARGS` in `zlab` runs a script of `w/gens`. To build an older commit there, send the commits as a git bundle first.
- `trio.sh "GAMES" BUILD [BUILD]` takes eight pictures of each game with our player and with a reference emulator, and `ser.sh OUT GAME-BUILD ... GAME-ref` puts them on one sheet. Do not name the same build twice: the two runs overwrite each other.
- `lib440.sh BUILD` does it with all games, three pictures each, in about seven hours. Run it again to go on.
- `st2.sh GAME:FRAME` lists what the game writes to the registers and the scroll in two frames, with the line. `st3.sh` and `st4.sh` find all games that change their maps or the scroll in the middle of a picture.
- The reference is for looking only. Its license does not fit ours, so no code comes from it.
- A speed difference that is the same in every scene is often code that moved. Compare the addresses of the two builds (`nm -n`) before looking for anything else.

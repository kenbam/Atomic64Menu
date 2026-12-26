---
name: in-game-panel
description: How the panel that opens inside a running game is built, changed and tested. Use before touching src/suspend or src/boot/cheat_engine.S, or to add a game to the tested list.
---

# The panel in a running game

Holding R, Z and Start for half a second opens a panel over the game: Continue, or Exit to menu. SC64 with Expansion Pak only.

## Where the code is

- `src/suspend/resident/layout.h` has every address and size. C, assembly and the linker script use it.
- `stub.S` runs on every exception, in the memory behind the exception vectors. `cheat_patcher` in `cheat_engine.S`
  puts it there, in place of the cheats, so cheats and the panel can't both be on.
  Four words in the middle of it belong to Banjo-Kazooie and stay as they are.
- `entry.S`, `panel.c` and the rest wait in cartridge memory at 0x13F00000. The stub swaps them with 8 KB of the
  game's memory through the buffer of the SC64, and swaps them back.
- `src/suspend/suspend.c` is the part in the menu.

The normal build compiles all of it. `resident.ld` stops the build if a piece gets too large.
See what is left with `mips64-elf-size -A build/resident/resident.elf`.

## Test a change

1. Build, and set the rig up as in the emulator-test skill.
2. `tools/emulator/panel_test.py MENU_ROM OUT_DIR ROM...` starts each game without the panel and with it. It opens the panel,
   continues, plays on, and exits to the menu. `closed` has to say that no bytes, registers or interrupts changed.
3. Look at the pictures it puts side by side. Look at games with 3D scenes, Banjo-Kazooie most of all: its copy protection
   breaks the perspective instead of stopping the game.
4. `RIG_WRITEBACK_MS=100000` is a card that never finishes a save. The panel has to say so and stay open.

The emulator can't show wrong cache handling, reads during a cartridge transfer, or a busy RSP. Those need the console.

## The tested list

`src/suspend/tested_games.c` turns the panel on for a game without asking. Only add a game that ran on a console: 10 minutes of
play, 20 times open and continue, a save, an exit, and the save still there. `src/suspend/candidates.txt` has games that
passed in the emulator.

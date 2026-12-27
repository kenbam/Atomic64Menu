---
name: in-game-panel
description: How the panel that opens inside a running game is built, changed and tested. Use before touching src/suspend or src/boot/cheat_engine.S, or to add a game to the tested list.
---

# The panel in a running game

Holding R, Z and Start for half a second opens a panel over the game: Continue, Suspend, or Exit to menu. SC64 with Expansion Pak only.

## Where the code is

- `src/suspend/resident/layout.h` has every address and size. C, assembly and the linker script use it.
- `stub.S` runs on every exception, in the memory behind the exception vectors. `cheat_patcher` in `cheat_engine.S`
  puts it there, in place of the cheats, so cheats and the panel can't both be on.
  Some games check words that the IPL3 left there. `src/boot/ipl3_words.h` lists them for this handler and the one of the
  cheats, and the build stops if one of them doesn't go around a word. If a game stops at the start or looks broken only
  with the panel, search its code for reads from 0x120 to 0x3F0 first, and add the word to that file.
- `entry.S`, `panel.c` and the rest wait in cartridge memory at 0x13F00000. The stub swaps them with 8 KB of the
  game's memory through the buffer of the SC64, and swaps them back.
- The guard in `stub.S` runs in the cartridge before the panel opens. It compares the code in the memory of the game with a copy in the
  cartridge. If the game wrote over it, the panel stays shut and the game goes on.
- `state.c` suspends a game and brings it back. It is a second program at the same address as the panel, with more code in 8 KB below
  it. The guard starts it at a clean moment: nothing but the VI interrupt is pending and the RSP, RDP and SI are idle. It only writes to
  cartridge memory. `src/suspend/state_file.c` in the menu writes that to the card, and checks all of it before a game goes on.
  A state has the folder of the player who played. The menu only uses that one, never who is chosen now. What the panel can't say in
  the game goes to `FAILURE_CART_ADDRESS`, and the menu says it at its next start. It is lost if the console is switched off.
  `state_format.h` has the format. Raise `STATE_VERSION` when it or `layout.h` changes.
- `src/suspend/suspend.c` is the part in the menu. `tested_games.c` also lists the games that can't have the panel.

The normal build compiles all of it. `resident.ld` stops the build if a piece gets too large.
See what is left with `mips64-elf-size -A build/resident/resident.elf`.

## Test a change

1. Build, and set the rig up as in the emulator-test skill.
2. `tools/emulator/panel_test.py MENU_ROM OUT_DIR ROM...` starts each game without the panel and with it. It opens the panel,
   continues, plays on, and exits to the menu. `closed` has to say that no bytes, registers or interrupts changed,
   and `changed_words` has to be empty.
3. Look at the pictures it puts side by side. Look at games with 3D scenes, Banjo-Kazooie most of all: its copy protection
   breaks the perspective instead of stopping the game.
4. Saves: hold the buttons from before a save until after it. The log has `SAVE changes` and `SAVE on card`. The panel has to stay
   shut in between, and the save on the card has to be the same as without the panel. Paper Mario saves right after a new file
   gets its name. With `RIG_WRITEBACK_MS=100000` the panel never opens.
5. `slow 1500 SKIP` in the script makes the SC64 answer too late, after SKIP commands. There may be no line `SC64 IGNORED`,
   and the game goes on.
6. NFL Quarterback Club 98 and All-Star Baseball 99 write over the code at 0x80000360. Take them out of the list of impossible games
   in a copy, and hold the buttons: nothing may happen, and there may be no line `EXC` with code 10.
7. `card out` takes the SD card out. Exit has to say so and stay in the game.
8. `tools/emulator/suspend_test.py MENU_ROM OUT_DIR ROM...` suspends each game and goes on in a new emulator that only gets the card.
   No byte of the memory and no register may be different. `card dead` while the menu writes, then `card ok`, has to end with
   the state on the card. Run it with `--format exfat` and `--format fat16` too: other clusters are free there, and the names in a
   folder follow other rules.
9. `tools/emulator/place_page_test.py MENU_ROM OUT_DIR ROM_A ROM_B` presses A before the page of a game knows if it is suspended.

A save that fails while the card stays in can't be noticed. `writeback_disable()` in the SC64 firmware then makes the command
`w` answer 0, the same as "written". The firmware would have to report that writing was turned off, for example with the second
value of the answer to `w`: 0 for fine, 1 for no card, 2 for a failed write. It has to come with a new firmware version, because
older ones leave there what was sent.

The emulator can't show wrong cache handling, reads during a cartridge transfer, or a busy RSP. Those need the console:
`console-test.md` is a list for the owner that takes 35 minutes. It includes `tests/console/cart_memory`, a ROM without a game that
fills the 8 MB for a suspended game, restarts and compares.

## The tested list

`src/suspend/tested_games.c` turns the panel on for a game without asking. Only add a game that ran on a console: 10 minutes of
play, 20 times open and continue, a save, an exit, and the save still there. `src/suspend/candidates.txt` has games that
passed in the emulator.
No game with a picture 640 pixels wide goes into the list before somebody has seen the panel in it.

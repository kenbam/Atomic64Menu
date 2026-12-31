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
  cartridge memory. On a console a command after the full sync keeps the RDP's `CMD_BUSY` set until the next list, as in 1080. No emulator
  shows that. The guard takes it as idle only if the list ends with a full sync and a pipe sync. `src/suspend/state_file.c` in the menu writes that to the card, and checks all of it before a game goes on.
  Before that no write to a Controller Pak may have come for `PAK_QUIET_FRAMES`, or half a save would stay on it. Ten games were measured
  in the emulator, five of them wrote save data, and the longest pause was 0.6 seconds. The guard sees the writes because
  the armed exception handler also goes there after each controller transfer. Writes from 0x8000 on are a Rumble Pak and don't count.
  How fast the sound plays can't be read from the console. `sound_speed.c` plays a little silence and measures how long that takes. `rcp_load` sets it again. With the wrong
  speed a game plays at another pitch, or has a gap in each picture like Tetrisphere.
  A state has the folder of the player who played. The menu only uses that one, never who is chosen now. What the panel can't say in
  the game goes to `FAILURE_CART_ADDRESS`, and the menu says it at its next start. It is lost if the console is switched off.
  `state_format.h` has the format. Raise `STATE_VERSION` when it or `layout.h` changes.
- `joybus.h` has how the 64 bytes for the controllers are laid out. Only controller 1 opens the panel and chooses in it. `stub.S` finds its command with or
  without bytes of 0xFF before it. `tools/check_panel_transfers.py` runs the finished exception handler with the transfers of libultra and others at each link, with 1 to 4
  controllers, one pulled out, and paks in each port. Add a transfer there if a game sends another kind: the emulator logs each new one as `JOYBUS`.
- `sound_queue.h`: the sound chip plays on while the panel is open, and runs out. Pokemon Puzzle League never gets ahead again after
  that and has a gap in each picture. So the panel remembers how much sound was left, and fills in as much silence when it closes. Not more, or the
  sound comes late.
- `src/suspend/suspend.c` is the part in the menu. `tested_games.c` also lists the games that can't have the panel.

The normal build compiles all of it. `resident.ld` stops the build if a piece gets too large.
See what is left with `mips64-elf-size -A build/resident/resident.elf`. The stack is the rest of the 8 KB. `tools/check_panel_stack.py` stops the build
if the deepest calls need more. In December 2026 the panel needed 672 of 916 bytes and `state.c` 744 of 1423. With `PANEL_AUTO=1` it is
672 of 740, so little is left for new code.

## A game that is never suspended

"The game was too busy" on a console, but not in the emulator, means that one condition of the guard is never true there. Count them: let
the guard jump to code elsewhere in cartridge memory that counts each condition in the free bytes at 0x800003F0, write the counts and the
registers to unused cartridge memory in `show_last_message`, and read that over USB with `sc64deployer dump`. A game that uses a
Controller Pak may only run unattended as a copy that sends no pak commands, checked with `RIG_PAK_LOG=1` in the emulator.

## How it looks

`screen.c` draws glass, a light behind the selected row, and smooth letters. It looks like the panel of the Genesis player, so change both.

- The glass is made from the picture in cartridge memory, never from what is on the screen.
- It is twice as large in a picture with more than 500 pixels in a line or 400 lines. A picture with less room than 224x136 gets the second layout of `layouts`, with less room than 168x86 no panel.
- In a picture with 640x480 pixels, the move to another row takes a third of a second. `screen_is_drawing()` reads the controller during that, or short presses would be lost.
- The letters are in `letters.h`, made by `tools/make_panel_letters.py`. They stay in the cartridge at `LETTERS_CART_ADDRESS`, and the CPU reads them from there.
- Rows have up to 20 letters, the small lines 26, from the space to `z`.
- `tests/host/test_panel_screen.c` opens it in seven kinds of pictures and in each state, checks that it only draws where the picture is kept, and that all is the same after closing.
  With a folder, and a picture of a game as PPM, it writes all states as pictures. That is much faster than the emulator for a change of the design.

## Emulators

The menu doesn't change the boot code of an emulator, because that isn't the one of a retail game. The emulator puts the handler into its memory itself.

- An emulator that can do it has `PANL` at 0x18 of its header. The menu then stages the panel and writes `EMULATOR_MARK`, see `suspend_stage_emulator()`.
- `src/panel.asm` in Atomic64 NES is the other half: it looks for the mark, copies the three pieces from the cartridge, moves its own exception vector
  to 0x80000120 and puts a jump to the handler in its place. It needs the memory from 0x80000090 to 0x800003F0 free, and the top 8 KB.
- Emulators set `Count` all the time, so the handler counts reads of the buttons there. The menu changes three words for that, see `PANEL_COUNT_OFFSET`.
- In the emulator-test rig this needs `RIG_EMULATOR=gopher64-spn` or another build with the change of `sc64.busy_until` in `cop0.rs`. Without it the SC64
  looks busy for ever and the panel closes after a second.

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
   A game can also write only to the words behind the code, from 0x800003E4 on. The guard doesn't touch them unless the first one is
   `MODE_SUSPEND` or `MODE_CONTINUE`. `poke` other values there and hold the buttons: `mem` has to show the same values.
7. `card out` takes the SD card out. Exit has to say so and stay in the game.
8. `tools/emulator/suspend_test.py MENU_ROM OUT_DIR ROM...` suspends each game and goes on in a new emulator that only gets the card.
   No byte of the memory and no register may be different. `card dead` while the menu writes, then `card ok`, has to end with
   the state on the card. Run it with `--format exfat` and `--format fat16` too: other clusters are free there, and the names in a
   folder follow other rules.
9. `tools/emulator/place_page_test.py MENU_ROM OUT_DIR ROM_A ROM_B` presses A from the first frame of the page of a game on.

A save that fails while the card stays in can't be noticed. `writeback_disable()` in the SC64 firmware then makes the command
`w` answer 0, the same as "written". The firmware would have to report that writing was turned off, for example with the second
value of the answer to `w`: 0 for fine, 1 for no card, 2 for a failed write. It has to come with a new firmware version, because
older ones leave there what was sent.

The emulator can't show wrong cache handling, reads during a cartridge transfer, or a busy RSP. Those need the console:
`console-test.md` is a list for the owner that takes 35 minutes. It includes `tests/console/cart_memory`, a ROM without a game that
fills the 8 MB for a suspended game, restarts and compares.

### Without a person at the controller

`make sc64 PANEL_AUTO=1` builds a menu that starts games by itself, and code in the game that presses the buttons and writes down what happens.
Never give it to anybody: it deletes saves in the folder `Panel test` and starts games. It keeps its own things in `/ptst` on the card, not in `/menu`,
and never touches the counter of the play time in the SC64. That counter runs on if it was running, so start the normal menu once before a test on a console.
Without the switch the panel is the same, byte for byte. The code is in `src/suspend/auto`, the scripts are in `tests/console/panel_auto`:

    python3 tests/console/panel_auto/panel_auto.py PART GAME OUT_DIR --menu MENU --card IMAGE     in the emulator, needs RIG_RUN or tools/emulator/run.sh
    python3 tests/console/panel_auto/panel_auto.py PART GAME OUT_DIR --menu MENU --console        with SC64_DEPLOYER and CONSOLE_POWER

`PART` is a number of `console-test.md`: 1, 3, 4, and 5 with `cart_memory.z64` built with `AUTO=1` as `MENU`. `short` suspends once.
On a console the same menu has to be `sc64menu.n64` on the card, because the bootloader of the SC64 loads it from there after Suspend and Exit.
`ROM.z64` with `ROM.ini` is in `Panel test` on the card.

- The PC fills the memory of the SC64 with other bytes while the N64 is off, because it keeps its contents on USB power. So a state can only come from the card.
- It has its own copy of the state, and compares checksums of the 8 MB and the registers after the game went on. `auto.h` says where everything is.
- The code in the game is at `AUTO_RAM_ADDRESS`. A pattern behind it shows whether the game uses that memory. A new game in `plan.py` needs a run where it stays.
- If the game reads or writes a Controller Pak in any port, the code presses nothing any more and writes a note, because there may be a pak with
  saves. But the first command has reached the pak then. So before a game runs on a console, run it with `--paks pak pak pak pak` in the emulator. It fails if the
  game sends any command to a pak. Such a game has `asks_for_paks = True` in `plan.py` and never runs on a console.
  Answering "no pak" instead isn't safe: libultra writes to a pak without asking first.
- `--paks` has what is in each controller, and so how many there are: `none`, `rumble` or `pak`. Run each game with 1, 2 and 4, each without paks and with one in each.
- A picture can be empty because a game shows nothing between two scenes. The test then opens the panel again after a second, up to 5 times, and the last line
  of the result says how often. If a game needs this in more than a few runs, look at it by hand: the panel may have the wrong address.
- A step can wait for a value in the memory of the game. Prefer that to a fixed time.
- The sound of every game is checked after each time it goes on. In the emulator there may be at most one gap per second, or 5 in all. On both, 3 seconds after the
  panel closes a game may have at most 0.75 buffers more sound ahead than before the panel opened the first time, and at least a quarter of it.
  The limits and the reasons are at the top of `panel_auto.py`.
- Tetrisphere often has a gap of less than 1 ms in each frame between choosing Suspend and leaving, and nobody knows why. The result has a NOTE then.
- After any change here, run the tests that have to fail: `--between byte`, `fixed`, `register`, `cut` and `older`, and builds with `AUTO_FAULT=1` and `2`.
  A build with `AUTO_FAULT=3` and `--pak-writes` has to pass: it looks as if the game wrote to a pak for a second after Suspend was chosen. The same build without
  the last `sw $t1, PAGE(suspend_moments)` of `transfer_ended` in `stub.S` has to fail.
- Before the result of a build with a fault counts, look into its ELF: `mips64-elf-objdump -d build/resident/state.elf`. A change that did not get into
  the build looks like a test that can't fail.

It can't hear the sound, see the TV, or press the reset button. It says so at the end.

## The two lists

All games that can have the panel offer Suspend, marked as experimental. `suspendable_games` in `src/suspend/tested_games.c` has the games where it isn't. A game gets in after parts 1 and 3 of
`tests/console/panel_auto` passed in the emulator with 1, 2 and 4 controllers, with and without paks, and then on a console.
Never start a game in an automatic test on a console if it sends any pak command in the emulator with paks in all four ports. Ogre Battle 64
rewrites the file table of a pak after Start on its title, and somebody's saves may be on it. The test code only stops after the first command. Add the game to `docs/25_menu_in_the_game.md` too.

`tested_games` turns the panel on for a game without asking. Only add a game that ran on a console: 10 minutes of
play, 20 times open and continue, a save, an exit, and the save still there. `src/suspend/candidates.txt` has games that
passed in the emulator.
No game with a picture 640 pixels wide goes into the list before somebody has seen the panel in it.

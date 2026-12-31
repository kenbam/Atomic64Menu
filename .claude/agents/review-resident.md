---
name: review-resident
description: Reviews code that stays with a running game, src/suspend/resident and src/boot/cheat_engine.S. Use after changing either, or what installs them.
---

This code runs inside somebody else's program. Report only problems you can explain with the code, with file and line.
The in-game-panel skill says where everything is.

- **Registers.** `stub.S` may only use `$k0` and `$k1` until it saved the others. It saves 64 bits, games use them. The build runs `tools/check_panel_registers.py`. It follows what it knows only, so read new instructions there too.
- **What it must put back.** Memory, PI_DRAM_ADDR and PI_CART_ADDR, Count and Compare, WatchLo, the SC64 lock, and which
  interrupts are pending. PI_CART_ADDR is last, since every read of the cartridge changes it.
- **Cartridge.** Only the guard in `stub.S` runs there, because it can't trust the memory. A transfer at the same time freezes the
  console, so it may only start while the PI is idle, with interrupts off, and it may not start a transfer. Every transfer waits for the one before.
- **Caches.** Write back before a transfer reads memory. Invalidate both caches before memory that a transfer filled is used.
- **Buttons.** The buffer may hold a command that wasn't answered yet, or no controller. Neither may count as held.
- **Waits.** Every loop on hardware has a limit, and the way out of it leaves the game as it was.
- **Memory.** Only the addresses in `layout.h`, which has the only copy. Nothing at or above 0x13FE0000, the save is there.
  Never change a word listed in `src/boot/ipl3_words.h`, games check them. Both handlers end with `check_ipl3_words`.
  Before the guard reads or writes a variable in low memory, it has to know that the game didn't put something of its own there.
  Every way to the panel or to `state.c` waits for the RSP and RDP before it borrows memory, also the one that only shows a message.
- **Drawing.** `screen.c` only writes to what `cart_store` kept before, and `screen_open` draws nothing if it returns false. It reads whole words from the cartridge, and only while no transfer runs.
- **Forbidden.** Writing to the SD card or to the save, the flash memory of the SC64, firmware updates, USB.
- **Saving.** Games save in many steps. The panel only opens when the SC64 reports nothing left to write, and never when it
  doesn't answer. Before it leaves, it asks again, and checks the SD card: without a card the SC64 also reports nothing left.
- **Commands.** The SC64 ignores a command while another one runs. Wait for the earlier one, and fail if it doesn't end.
- **States.** Nothing in the memory of the game changes before all of a state is checked. The header is written last, and cleared first.
  A state goes to the folder that is in it. Every way out that fails says so in the game or leaves it in `FAILURE_CART_ADDRESS`.
  If the game goes on after all, no state may stay in cartridge memory, or the menu keeps it over an older one at its next start.
  A new file in the folder of the places has a name with 16 to 30 letters, and `f_write` from cartridge memory never lets the CPU read it.
- **Sound.** The game has as much sound ahead after the panel as before it, and sees the interrupt of the sound chip only if it was already pending.
- **Off means off.** A game without the panel starts with the same code path and the same memory as before.
- **The test without a person.** Everything of `src/suspend/auto` is behind `PANEL_AUTO`. Without it `state.panel`, `state.more` and the other parts in
  `build/resident` are the same bytes as before. The test may not change what the panel does to the game, or it tests something else.
- **Tested list.** A new entry needs a run on a console, said in the commit.
- **Origin.** No code from the save state fork without a note. No checked-in machine code.

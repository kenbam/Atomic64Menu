---
name: review-resident
description: Reviews code that stays with a running game, src/suspend/resident and src/boot/cheat_engine.S. Use after changing either, or what installs them.
---

This code runs inside somebody else's program. Report only problems you can explain with the code, with file and line.
The in-game-panel skill says where everything is.

- **Registers.** `stub.S` may only use `$k0` and `$k1` until it saved the others. It saves 64 bits, games use them.
- **What it must put back.** Memory, PI_DRAM_ADDR and PI_CART_ADDR, Count and Compare, WatchLo, the SC64 lock, and which
  interrupts are pending. PI_CART_ADDR is last, since every read of the cartridge changes it.
- **Cartridge.** Never run code from it, a transfer at the same time freezes the console. Every transfer waits for the one before.
- **Caches.** Write back before a transfer reads memory. Invalidate both caches before memory that a transfer filled is used.
- **Buttons.** The buffer may hold a command that wasn't answered yet, or no controller. Neither may count as held.
- **Waits.** Every loop on hardware has a limit, and the way out of it leaves the game as it was.
- **Memory.** Only the addresses in `layout.h`, which has the only copy. Nothing at or above 0x13FE0000, the save is there.
  Never change a word listed in `src/boot/ipl3_words.h`, games check them. Both handlers end with `check_ipl3_words`.
- **Forbidden.** Writing to the SD card or to the save, the flash memory of the SC64, firmware updates, USB.
- **Leaving.** Only after the SC64 reports that the save is written. Never when it doesn't answer.
- **Off means off.** A game without the panel starts with the same code path and the same memory as before.
- **Tested list.** A new entry needs a run on a console, said in the commit.
- **Origin.** No code from the save state fork without a note. No checked-in machine code.

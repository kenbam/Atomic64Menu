[Back to the index](./00_index.md)
# Cheats

GameShark and Action Replay codes work without a GameShark. You need an Expansion Pak, and a cheat file next to the game.
Don't plug a real cheat cartridge between the console and the flashcart.

## Choose cheats
Press `Start` on the page of a game. Turn cheats on and off with `A`, then press `Start` to play.
The menu remembers the choice in the `.ini` file of the ROM. It never changes the cheat file.

- Cheats that are on come first. Then lives, health, ammo, time, money, unlocks and level select, then the rest from A to Z.
- If the game also has mods, `Left` and `Right` switch between the two lists.
- "Code 1" and "Code 2" are cheats with the same name but different codes, usually for two versions of the game. Cheat files
  don't say which is which. If one does nothing, turn it off and try the other.
- Some mods are programs of their own, and cheats for the game would change the wrong memory. The menu notices this when the
  start of the program is different. Such a mod and cheats turn each other off.

## Cheat files
A cheat file is next to the ROM and has its name, with the extension `datel.txt`.

- A line is an 8 digit address, a space, a 4 digit value, a space, and the name of the cheat.
- Further codes of the same cheat follow without a name, or repeat the name. An empty line ends a cheat.
- Lines that start with `#`, `;` or `//` are comments.
- A line that starts with `: ` is off until it is chosen in the menu.
- Enabler codes, such as the ones with "(M)" or "Must Be On" in their name, are not needed. The menu ignores them.
- Conditions without a code that they turn on, such as "Activator 1 P1", are not shown.
- Up to 512 codes can be on at the same time.

e.g. For Majoras Mask (USA):
```text
F1096820 2400 Activator
FF000220 0000
811F05AA FFFF Complete Bomber's Notebook
811F05AC FFFF
811F05AE FFFF
811F05B0 FFFF
810F6C3C 2400 Disable 3-day Timer
811EF6B6 FFFF Enable All Owl Statues
810A6A0E 6A40 Get Items From Anywhere
```

e.g. For Super Mario 64:
```text
8033B21D 0064 Super mario 64 infinite lives
80207723 0001 120 stars part 1
8020770B 00C7 120 stars part 2
50001101 0000 120 stars part 3
8020770C 00FF 120 stars part 4
```

e.g. For Paper Mario
```text
F106D650 2400 Enable Code (Must Be On)
8110DD9C 03E7 Infinite Max Coins 
50000601 0000 Infinite Max HP + FP 
8010DD91 0063
8110E01E 0007 Have All Star Spirits 
8010DD99 0063 Max Level 
8010DDA0 0063 Max Star Points 
8010DD98 007F Max Badge Points 
8010DD9F 00A0 Max Star Pieces
8010E0BD 00A0
50000C08 0000 Have All Members in your party
8010DDAC 0001
8010DD91 0002 Have Hammer (Level 3)
8010DD90 0002 Have Jump Boots (Level 3)
8010DDA0 0000 No Star Points (0) (If Games hangs at level up, enable this cheat and don't disable it whatsoever!)
D0071337 0020 Press L Button  For Moon Jump
8010DAF4 0043
8110E020 0707 Infinite Star Power
```

## What doesn't work
- Codes that wait for the button of a GameShark, and `DE` codes. Codes for the Xplorer 64 are unlikely to work.
- Games made with libdragon. They start without cheats. Xeno Crisis is one of them.
- F-Zero X together with its expansion disk.
- While cheats are on, games see 4 MB of memory, because the cheats use the rest. Games that need the Expansion Pak still see all of it.
- Donkey Kong 64 leaves room for about 40 codes. The menu skips those that don't fit.
- A code is made for one version of a game. If it does nothing or the game crashes, it is probably for another one.

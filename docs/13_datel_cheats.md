[Return to the index](./00_index.md)
## Cheats (Gameshark, etc.)

> [!WARNING]
> **THIS FEATURE IS EXPERIMENTAL**

The N64FlashcartMenu has underlying support for the cheat code types made popular by the peripherals:
- GameShark
- Action Replay

Another product by Blaze, called the Xploder64/Xplorer64 also existed in some regions, but these codes are unlikely to work (yet).

> [!CAUTION]
> It is not advised to connect a physical cheat cartridge in conjunction with most flashcarts.

> [!WARNING]
> The N64FlashcartMenu can only support cheat codes based on Datel carts when **also** using an Expansion Pak. Codes will not be loaded when the Expansion Pak is not found.

Caveats:
- Requires an Expansion Pak to work.
- Codes that require a button to pressed are not yet supported (TODO: possible with the SC64, requires hook).
- `DE` codes are ignored.
- Games made with libdragon are not supported. They start without cheats.
- Games see 4 MB of memory while cheats are on, because the cheats use the rest. Games that need the Expansion Pak still see all of it.
- Donkey Kong 64 leaves only 512 bytes free for cheats, enough for about 40 codes. The Zelda games have room for about 330.
  The menu does not turn on a cheat that has no space left, and names one that was on before and no longer fits.
- Codes are made for one version of a game. If a cheat does nothing, or the game crashes, the code is probably for another one.
- The cheat engine is subtly different from an actual GameShark and ED64 implementation so working enable and cheat codes may vary.

### Choosing cheats
Press `Start` on the page of a game. Turn cheats on and off with `A`, then press `Start` to play.
The menu remembers the choice in the `.ini` file of the ROM. It never changes the cheat file.
When a new cheat file has another name for the same cheat, the cheat stays on.

- Cheats that are on come first. Then lives, health, ammo, time, money, unlocks and level select, then the rest from A to Z.
- What a cheat changes, such as money or open levels, can stay in your save when the game saves. The menu keeps the last 8 versions
  of each save, so you can go back to one from before. See [older saves](./10_getting_started_sd.md#older-saves).
  That does not cover Controller Paks. For those, [make a backup](./15_controller_paks.md) before you turn on cheats.
- If the game also has mods, `Left` and `Right` switch between the two lists.
- "Can't run" marks a cheat that would change memory the cheat engine needs, or has a code type the menu does not know. These are at the end of the list.
- "Code 1" and "Code 2" are cheats with the same name but different codes, usually for two versions of the game. If one does
  nothing, turn it off and try the other. Better, make a file for your version of the game, see below.
- Some mods are programs of their own, and cheats for the game would change the wrong memory. The menu notices this when the
  start of the program is different. Such a mod and cheats turn each other off.

### Cheat files
A cheat file is next to the ROM and has its name, with the extension `datel.txt`.

- A line is an 8 digit address, a space, a 4 digit value, a space, and the name of the cheat.
- Further codes of the same cheat follow without a name, or repeat the name. An empty line ends a cheat.
- If one code of a cheat can't be used, such as `8033B1?? 0020`, the menu does not show the cheat.
- Lines that start with `#`, `;` or `//` are comments.
- A line that starts with `: ` is off until it is chosen in the menu.
- Enabler codes, such as the ones with "(M)" or "Must Be On" in their name, are not needed. The menu ignores them.
- Conditions without a code that they turn on, such as "Activator 1 P1", are not shown.
- Up to 512 codes can be on at the same time.

### Cheat files for your version of a game
Lists on the web often mix the codes for all versions of a game. A code for another version does nothing, or crashes the game.
`python tools/cheats/make_cheat_files.py D:/ Cheats out` makes files for the exact version of each ROM on the card `D:/`, from the
cheat files of [Project64](https://github.com/project64/project64/tree/1bde8589e95478a7e82bfa67e84c3face0802e1b/Config/Cheats).
Download that folder as `Cheats` first. The result goes to `out`, with the folders of the card. Copy it over the card if you like it.
`tools/cheats/choose_cheats.py` makes a short list for each game from these files, with the most wanted cheats at the top.
A cheat that is on stays on if the new file has the same codes for it.

### Examples
These are for the versions named here. For Majoras Mask (USA):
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
80207723 0001 120 stars
8020770B 00C7
50001101 0000
8020770C 00FF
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

### Current community reported issues
These issues have been reported as differences when comparing a real GS device (or proved working on an ED64):
 - F-Zero X when using the DD expansion kit (due to unloading of cheats).
 - Xeno Crisis cheats do not work (this game was based on later versions of libDragon and is incompatible due to ipl3 clearing RDRAM).
 - AeroGauge (EUR) no damage hangs the game on impact.

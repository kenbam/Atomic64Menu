[Back to the index](./00_index.md)
# Cheats

GameShark and Action Replay codes work without a GameShark. You need an Expansion Pak, and a cheat file next to the game.
Don't plug a real cheat cartridge between the console and the flashcart.

## Choose cheats
Press `Start` on the page of a game. Turn cheats on and off with `A`, then press `Start` to play.
The menu remembers the choice in the `.ini` file of the ROM. It never changes the cheat file.
When a new cheat file has another name for the same cheat, the cheat stays on.

- Cheats that are on come first. Then lives, health, ammo, time, money, unlocks and level select, then the rest from A to Z.
- If the game also has mods, `Left` and `Right` switch between the two lists.
- "Can't run" marks a cheat that would change memory the cheat engine needs, or has a code type the menu does not know. These are at the end of the list.
- "Code 1" and "Code 2" are cheats with the same name but different codes, usually for two versions of the game. If one does
  nothing, turn it off and try the other. Better, get a file for your version, see below.
- Some mods are programs of their own, and cheats for the game would change the wrong memory. The menu notices this when the
  start of the program is different. Such a mod and cheats turn each other off.

## Cheat files
A cheat file is next to the ROM and has its name, with the extension `datel.txt`.

- A line is an 8 digit address, a space, a 4 digit value, a space, and the name of the cheat.
- Further codes of the same cheat follow without a name, or repeat the name. An empty line ends a cheat.
- If one code of a cheat can't be used, such as `8033B1?? 0020`, the menu does not show the cheat.
- Lines that start with `#`, `;` or `//` are comments.
- A comment such as `# note: Cheats stop in level 3.` before the first cheat is shown below the list. Only the first one counts, and there is room for 51 letters.
- A line that starts with `: ` is off until it is chosen in the menu.
- Enabler codes, such as the ones with "(M)" or "Must Be On" in their name, are not needed. The menu ignores them.
- Conditions without a code that they turn on, such as "Activator 1 P1", are not shown.
- Up to 512 codes can be on at the same time.
- A file can have 1 MB. A list of more than about 10,000 cheats can be too long for the screen where you choose them.
- If the cheats that are on can't be loaded, the menu asks whether to start the game without them.

For Majora's Mask (USA):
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

## Cheat files for your version of a game
Lists on the web often mix the codes for all versions of a game. The [setup tool](./10_getting_started_sd.md#more) makes files for exactly your ROMs, from the cheat files of [Project64](https://github.com/project64/project64/tree/1bde8589e95478a7e82bfa67e84c3face0802e1b/Config/Cheats). It leaves out a cheat when it isn't clear which version it is for, or when it crashes the game at the start.

`tools/cheats/choose_cheats.py` makes a short list for each game from these files, with the most wanted cheats at the top. A cheat that is on stays on if the new file has the same codes for it.

## What doesn't work
- Codes that wait for the button of a GameShark, and `DE` codes. Codes for the Xplorer 64 are unlikely to work.
- Games made with RDK or libdragon. They start without cheats. Xeno Crisis is one of them.
- F-Zero X together with its expansion disk.
- While cheats are on, games see 4 MB of memory, because the cheats use the rest. Games that need the Expansion Pak still see all of it.
- Donkey Kong 64 leaves room for about 40 codes, the Zelda games for about 330. The menu does not turn on a cheat that has no space left, and names one that was on before and no longer fits.
- What a cheat changes, such as money or open levels, can stay in your save. The menu keeps the last 8 versions, see [Saves](./23_saves.md). That does not cover Controller Paks, so [make a backup](./15_controller_paks.md) of those before you turn on cheats.
- A code is made for one version of a game. If it does nothing or the game crashes, it is probably for another one.

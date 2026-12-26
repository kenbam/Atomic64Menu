[Back to the index](./00_index.md)
# Mods and translations

The menu can change a game while it loads. The ROM on the SD card stays as it is, and only the changes take space.

Press `Start` on the page of a game. Go to the mods with `Right`, choose one with `A`, then press `Start` to play. The menu remembers the choice in the
`.ini` file of the ROM. Each mod has its own save file, `<ROM name>.<mod name>.sav`.

## Add a mod
An `.ips` patch can go next to its game, with the name of the game at the start of its name. Open it in the menu and press `A`.
The menu moves it to the mods of that game and turns it on. For everything else, prepare the mod on the PC.

Apply the patch to your ROM on the PC with the tool its author recommends. Then make the file for the menu:

    python3 tools/mods/make_mod.py original.z64 patched.z64 "Name of the mod" D:/menu

It goes to `menu/mods/<check code of the original ROM>/<name>.ips`. A mod that changes more than 4 MB becomes a complete ROM,
`<name>.z64`, which starts as fast as any game. The folder makes sure that a mod is only offered for the
ROM it was made for.

IPS patches and patched `.z64` ROMs work without the tool, if you put them in the right folder. Its check code is on the page of the game: `R`, **Advanced**, **ROM information**.

## Limits
- An IPS patch can change the first 64 MB minus 128 KB.
- The save type of the original is used, unless the header of the mod names one. Set it in the options of the ROM if a mod
  needs another.
- A game that starts with a 64DD disk runs without mods.

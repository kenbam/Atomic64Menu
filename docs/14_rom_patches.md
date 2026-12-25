[Return to the index](./00_index.md)
## Mods and translations

The menu can change a game while it loads. The ROM on the SD card stays as it is, and only the changes take space.

Press `Start` on the page of a game. Choose a mod with `A`, then press `Start` to play. The menu remembers the choice in the
`.ini` file of the ROM. Each mod has its own save file, `<ROM name>.<mod name>.sav`.

### Adding a mod
Apply the patch to your ROM on the PC with the tool its author recommends. Then make the file for the menu:

    python3 tools/mods/make_mod.py original.z64 patched.z64 "Name of the mod" D:/menu

It goes to `menu/mods/<check code of the original ROM>/<name>.ips`. The folder makes sure that a mod is only offered for the
ROM it was made for.

IPS patches work without the tool, if you put them in the right folder. The page `Extra Info` of a game shows its check code.

### Limits
- The patched ROM can have up to 64 MB minus 128 KB.
- The save type and the CIC type of the original are used. Set them in the options of the ROM if a mod needs others.

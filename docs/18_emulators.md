[Back to the index](./00_index.md)
# NES, SNES, Game Boy and other systems

Open a game for one of these systems like an N64 game. The menu starts it in an emulator that runs on the N64. The emulators are projects of
their own and are not part of the menu. Put them in `/menu/emulators` on the SD card, with these names:
- **NES**: [Neon64 v1.2/v0.3c/v2](https://github.com/hcs64/neon64v2/releases) by *visor / hcs64* - `neon64bu.rom`
- **SNES**: [sodium64](https://github.com/Hydr8gon/sodium64/releases) by *Hydr8gon* - `sodium64.z64`
- **Game Boy**/**GB Color**: [gb64](https://lambertjamesd.github.io/gb64/romwrapper/romwrapper.html) by *lambertjamesd* - `gb.v64`/`gbc.v64` ("Download Emulator" button)
- **SMS**/**GG**: [smsPlus64](https://github.com/fhoedemakers/smsplus64/releases) by *fhoedmakers* - `smsPlus64.z64`
- **Fairchild Channel F**: [Press-F-Ultra](https://github.com/celerizer/Press-F-Ultra/releases) by *celerizer* - `Press-F.z64`

> [!WARNING]
> **NES**: [Neon64 v1.2/v0.3c](https://hcs64.com/neon64.html) in-game autosaves may fail (work around using save states).

An existing save that is smaller than the emulator needs is copied to `<name>.sav.bak` and then extended. The saved data is not changed.

The menu keeps [older saves](./23_saves.md#older-saves) of these games too. Press `R` on the game page and choose **Older saves**.

These games are in the history and the favorites, have a playtime and start from there like N64 games.

### Covers
Put a PNG with the name of the game file next to the game, or in the folder of `menu/metadata` with its ending. For `Mega Man 2 (USA).nes` that is `Mega Man 2 (USA).png`, or `menu/metadata/nes/Mega Man 2 (USA).png`. It can have up to 158x158 pixels.

The folders are `nes`, `sfc`, `smc`, `gb`, `gbc`, `sms`, `gg`, `sg` and `chf`.

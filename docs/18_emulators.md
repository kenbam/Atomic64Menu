[Return to the index](./00_index.md)
## Emulators
N64FlashcartMenu supports multiple emulators that are compatible with the N64. At the time of writing, current emulator support includes NES, SNES, GB, GBC, SMS, GG, and CHF ROMs.

Emulators should be added to the `/menu/emulators` directory on the SD card. N64FlashcartMenu currently supports the following emulators and associated ROM file names:
- **NES**: [Neon64 v1.2/v0.3c/v2](https://github.com/hcs64/neon64v2/releases) by *visor / hcs64* - `neon64bu.rom`
- **SNES**: [sodium64](https://github.com/Hydr8gon/sodium64/releases) by *Hydr8gon* - `sodium64.z64`
- **Game Boy**/**GB Color**: [gb64](https://lambertjamesd.github.io/gb64/romwrapper/romwrapper.html) by *lambertjamesd* - `gb.v64`/`gbc.v64` ("Download Emulator" button)
- **SMS**/**GG**: [smsPlus64](https://github.com/fhoedemakers/smsplus64/releases) by *fhoedmakers* - `smsPlus64.z64`
- **Fairchild Channel F**: [Press-F-Ultra](https://github.com/celerizer/Press-F-Ultra/releases) by *celerizer* - `Press-F.z64`

> [!WARNING]
> **NES**: [Neon64 v1.2/v0.3c](https://hcs64.com/neon64.html) in-game autosaves may fail (work around using save states).

An existing save that is smaller than the emulator needs is copied to `<name>.sav.bak` and then extended. The saved data is not changed.

The menu keeps [older saves](./10_getting_started_sd.md#older-saves) of these games too. Press `R` on the game page and choose **Older saves**.

These games are in the history and the favorites, have a playtime and start from there like N64 games.

### Covers
The page of a game, and the [covers](./31_file_browser.md) in Files, History, Favorites and Playtime, show a picture with the name of the game file. For `Mega Man 2 (USA).nes`, the menu looks for:
1. `Mega Man 2 (USA).png` next to the game
2. `sd:/menu/metadata/nes/Mega Man 2 (USA).png`

The folder in `metadata` has the ending of the game file in lower case: `nes`, `sfc`, `smc`, `gb`, `gbc`, `sms`, `gg`, `sg` or `chf`. The picture is a PNG of up to 158x158 pixels.

If you are an emulator developer and are interested in adding your emulator, take a look at this [template pull request](https://github.com/Polprzewodnikowy/N64FlashcartMenu/pull/178).

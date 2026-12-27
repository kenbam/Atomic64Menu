[Back to the index](./00_index.md)
# NES, SNES, Game Boy and other systems

Open a game for one of these systems like an N64 game. The menu starts it in an emulator that runs on the N64. The emulators are the work of other people.

| Games | Emulator | How to get it |
| --- | --- | --- |
| **NES** `.nes` | [neon64](https://github.com/kenbam/neon64v2) by Adam Gashlin (hcs), in a version made for this menu | the setup tool |
| **SNES** `.sfc`, `.smc` | [sodium64](https://github.com/ironangelo/sodium64) by Hydr8gon, with the later work of ironangelo | the setup tool |
| **Channel F** `.chf` | [Press F Ultra](https://github.com/celerizer/Press-F-Ultra) by Keith Bourdon (celerizer) | the setup tool, and the two Channel F system files, see below |
| **Game Boy** `.gb`, **Game Boy Color** `.gbc` | [gb64](https://lambertjamesd.github.io/gb64/romwrapper/romwrapper.html) by lambertjamesd | download it there with **Download Emulator**. Put it on the card twice, as `gb.v64` and `gbc.v64` |
| **Master System** `.sms`, **Game Gear** `.gg`, **SG-1000** `.sg` | [smsPlus64](https://github.com/fhoedemakers/smsplus64/releases) by Frank Hoedemakers | download it there. The file is `smsPlus64.z64` |

The [setup tool](./10_getting_started_sd.md) asks for the emulators when it finds games for them on the card. `--emulators yes` gets them without asking. An emulator that you put on the card yourself stays. To change to the one of the tool, delete yours and run the tool with `--emulators yes`. Your saves work in both if yours is neon64 version 2 or any sodium64.

Without the tool, unpack `emulators.zip` from the [releases](https://github.com/kenbam/N64FlashcartMenu/releases) and copy the folder `menu` in it to the card. All emulators are in `/menu/emulators`. `credits.txt` there says who made them, which version it is, and where the source is. If a file is missing, the page of the game says which one and where it goes.

Why the last two are missing in the download: every gb64 contains parts of Nintendo's development kit, and one part of smsPlus64 has a license that does not go together with the rest.

## What works
### NES
- The homebrew games we tried run at full speed. If the chip in a cartridge is not known, you see "Unsupported mapper".
- For a European game that runs too fast, hold `L` and `R` and choose **Reboot PAL**.
- **Games save by themselves.** After you save in a game, wait 10 seconds before you switch the console off. To be sure, hold `L` and `R`, choose **Save**, wait for "Save ok!" and then 5 more seconds, because the save still goes to the SD card. Another version of neon64 may only save this way, and then the page of the game says so.
- If the power goes out while a save is written, you keep the save before it.
- Homebrew that saves to its own cartridge flash can keep up to 28 KB. If a game wants more, you see "Save too large" and the save before stays.
- In Mickey's Safari in Letterland, parts of the picture can be one line too high or too low. The cartridge has Acclaim's own version of the MMC3 chip, which counts lines at a different moment. The Incredible Crash Dummies shows the same in a few pictures, and other Acclaim games with this chip may too.
- `Z` is Select.
- A save from an emulator on a PC doesn't work here. The game starts without it.

### SNES
- The `C` buttons are A, B, X and Y as on the SNES. `A` is Start, `B` is Select, and `Start` opens the settings of the emulator.
- Many games are playable, and busy scenes are slower than on a SNES. The author measured about 43 frames a second in races of Super Mario Kart and F-Zero on an N64 with an Expansion Pak.
- Games with a Super FX or SA-1 chip do not run, such as Star Fox, Yoshi's Island, Super Mario RPG and Kirby Super Star.
- The game saves by itself.

### Channel F
- Make a folder `press-f` at the top of the card and put `sl31253.bin` and `sl31254.bin` in it. They are the program inside every Channel F and belong to its maker, so they are in no download here.
- The console had no saves.

### Game Boy and Game Boy Color
- Games save.

### Master System, Game Gear and SG-1000
- Games with a battery save by themselves. Wait ten seconds after you saved before you switch the console off. Versions of smsPlus64 by Frank Hoedemakers can't save.
- `Z` is Pause.

## Saves
Keep the games of each console in their own folder. Two games with the same name in one folder share one save, such as `Tetris.nes` and `Tetris.gb`, and one can overwrite the save of the other.

An existing save that is smaller than the emulator needs is copied to `<name>.sav.bak` and then extended. The saved data is not changed.

The flashcart needs a save file before the game starts. If the game never saved, the menu deletes the empty file when you come back.

The menu keeps [older saves](./23_saves.md#older-saves) of these games too. Press `R` on the game page and choose **Older saves**.

These games are in the history and the favorites, have a playtime and start from there like N64 games.

## Covers
Put a PNG with the name of the game file next to the game, or in the folder of `menu/metadata` with its ending. For `Mega Man 2 (USA).nes` that is `Mega Man 2 (USA).png`, or `menu/metadata/nes/Mega Man 2 (USA).png`. It can have up to 158x158 pixels.

The folders are `nes`, `sfc`, `smc`, `gb`, `gbc`, `sms`, `gg`, `sg` and `chf`.

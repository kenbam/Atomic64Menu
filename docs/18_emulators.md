[Back to the index](./00_index.md)
# NES, SNES, Game Boy and other systems

Open a game for one of these systems like an N64 game. The menu starts it in an emulator that runs on the N64. Most of the emulators are the work of other people.

| Games | Emulator | How to get it |
| --- | --- | --- |
| **NES** `.nes` | [Atomic64 NES](https://github.com/kenbam/Atomic64NES), based on [Neon64 2.0](https://github.com/hcs64/neon64v2) by Adam Gashlin (hcs) | in the download |
| **SNES** `.sfc`, `.smc` | [n64-snes](https://github.com/kenbam/n64-snes), this project's version of [sodium64](https://github.com/Hydr8gon/sodium64) by Hydr8gon, with the later work of [ironangelo](https://github.com/ironangelo/sodium64) | in the download |
| **Channel F** `.chf` | [Press F Ultra](https://github.com/celerizer/Press-F-Ultra) by Keith Bourdon (celerizer) | in the download, and the two Channel F system files, see below |
| **Game Boy** `.gb`, **Game Boy Color** `.gbc` | [Atomic64 Game Boy](https://github.com/kenbam/Atomic64GameBoy), a new emulator of this project. The CPU is from gb64 | in the download |
| the same, if you prefer it | [gb64](https://lambertjamesd.github.io/gb64/romwrapper/romwrapper.html) by lambertjamesd | download it there with **Download Emulator**. Put it on the card twice, as `gb.v64` and `gbc.v64` |
| **Genesis** `.md`, `.gen`, `.smd` | [Atomic64 Genesis](https://github.com/kenbam/Atomic64Genesis), a new emulator of this project and a work in progress | in the download |
| **Master System** `.sms`, **Game Gear** `.gg`, **SG-1000** `.sg` | [smsPlus64](https://github.com/kenbam/smsPlus64), this project's version of [smsPlus64](https://github.com/fhoedemakers/smsplus64) by Frank Hoedemakers | in the download |

The page of a game shows the buttons that are different from the console it was made for, and how to leave it. `RESET` on the console brings you back to the menu from every emulator. After you save in a game, wait 10 seconds before you press it.

The emulators are in `n64-menu-complete.zip` and `n64-menu.zip`, see [Setting up a card](./10_getting_started_sd.md). They are in `/menu/emulators` on the card. `credits.txt` there says who made them, which version it is, and where the source is. If a file is missing, the page of the game says which one and where it goes. To update one, copy the new file over the old one. Your saves work in the new one if yours is neon64 version 2 or any sodium64.

Why gb64 is missing in the download: every build of it contains parts of Nintendo's development kit.

## What works
### NES
- The homebrew games tested run at full speed. If the chip in a cartridge is not known, you see "Unsupported mapper".
- Hold `R`, `Z` and `Start` for half a second to go back to the menu, as in [N64 games](./25_menu_in_the_game.md). It needs a SummerCart64 and an Expansion Pak.
- On the Analogue 3D, NES games need Atomic64 NES, which comes with the menu since 1.4.0. Older ones freeze after some seconds, because that console loses some of the data for the sound and the picture. It is not known whether an update of the Analogue 3D alone also helps: the older neon64 was only tried with its firmware 1.5.1, and 1.6.1 still loses data, which Atomic64 NES sends again.
- For a European game that runs too fast, hold `L` and `R` and choose **Reboot PAL**.
- **Games save by themselves.** After you save in a game, wait 10 seconds before you switch the console off. To be sure, hold `L` and `R`, choose **Save**, wait for "Save ok!" and then 5 more seconds, because the save still goes to the SD card. Neon64 itself may only save this way, and then the page of the game says so.
- If the power goes out while a save is written, you keep the save before it.
- Homebrew that saves to its own cartridge flash can keep up to 28 KB. If a game wants more, you see "Save too large" and the save before stays.
- In Mickey's Safari in Letterland, parts of the picture can be one line too high or too low. The cartridge has Acclaim's own version of the MMC3 chip, which counts lines at a different moment. The Incredible Crash Dummies shows the same in a few pictures, and other Acclaim games with this chip may too.
- `Z` is Select.
- A save from an emulator on a PC doesn't work here. The game starts without it.

### SNES
- The `C` buttons are A, B, X and Y as on the SNES. `A` is Start, `B` is Select, and `Start` opens the settings of the emulator.
- Many games are playable, and busy scenes are slower than on a SNES. On an N64 with an Expansion Pak, Super Mario World, A Link to the Past and Super Metroid run at full speed or within 1 % of it, Donkey Kong Country and Mega Man X2 between 97 and 99 %, and F-Zero, Super Mario Kart, Pilotwings and Mega Man X3 between 90 and 95 %.
- Mega Man X2 and X3, which have a Cx4 chip, need an Expansion Pak.
- Games with a Super FX, SA-1 or S-DD1 chip do not run, such as Star Fox, Yoshi's Island, Super Mario RPG, Kirby Super Star and Star Ocean. The page of the game says so, and **Start anyway** tries it.
- The game saves by itself.

### Channel F
- Make a folder `press-f` at the top of the card and put `sl31253.bin` and `sl31254.bin` in it. They are the program inside every Channel F and belong to its maker, so they are in no download here.
- The console had no saves.

### Game Boy and Game Boy Color
- In gb64, games don't save by themselves. The page of the game shows the button for it.
- In Atomic64 Game Boy, they do. After you save in a game, wait 10 seconds before you press `RESET` or switch the console off. A few games never stop writing to their save memory. For those a save starts every 30 seconds.
- With both on the card, choose one in the settings, under **Game Boy emulator**. The page of a game shows the buttons of the one that starts.
- **Each has its own saves.** gb64 uses `Tetris.sav` for `Tetris.gb`, and Atomic64 Game Boy uses `Tetris.gb.atomic`, so a game starts from the beginning in the other one. Nothing is lost: go back in the settings and the save is there again. Older saves are separate too.
- A menu of version 1.2 or older forgets the choice when it saves its settings. If the saves of Atomic64 Game Boy seem to be gone after you used one, choose the emulator again.
- Don't rename `atomic-gb.z64` to `gb.v64` or `gbc.v64`. An older menu would then let it use the saves of gb64.

### Genesis
- A work in progress. One game was played at length. Others may run slowly, look wrong or stop.
- The stick or the D-pad moves. `A` is C, `B` is B, `Z`, `L` and `R` are A, and `Start` is Start. Three-button pads only.
- Hold `Z`, `R` and `Start` for half a second to save where you are, or to go back there. The place is on the SD card when the panel says "on the card", and you can switch the console off then. The page of the game has **Continue** and **Start from the beginning**.
- **Exit** on that panel goes to the menu. It waits until a save of the game is on the SD card. Your place is only kept if you saved it there first.
- Each game has one place, and saving again replaces it. The game's own saves stay as they are. Each player has their own places, in `menu/suspended` or the folder `suspended` of the player.
- An update of the emulator can make a place unusable. The game says so and starts from the beginning. For what matters, also use the game's own save.
- Games of up to 4 MB. The page of a larger game says so, and it doesn't start.
- Games with a battery save by themselves. After you saved in the game, wait ten seconds before you press `RESET` or switch the console off. An `.smd` file of more than 2 MB doesn't save. Other formats do.
- It is made for the SummerCart64. Other flashcarts are untested.
- A `.md` or `.bin` file is a game if its header says "SEGA" or it is an `.smd` file. `.md` files that are not games, such as `README.md`, open as text.
- A `.bin` file shows in the list like any other file. Open it, and it starts if it is a Genesis game.

### Master System, Game Gear and SG-1000
- Games with a battery save by themselves. Wait ten seconds after you saved before you switch the console off. If you still have smsPlus64 from Frank Hoedemakers on the card, games can't save. Replace it with the one from the download.
- `Z` is Pause.

## Saves
Keep the games of each console in their own folder. Two games with the same name in one folder share one save, such as `Tetris.nes` and `Tetris.gb`, and one can overwrite the save of the other.

An existing save that is smaller than the emulator needs is copied to `<name>.sav.bak` and then extended. The saved data is not changed.

The menu keeps [older saves](./23_saves.md#older-saves) of these games too. Choose **Older saves** on the page of the game. In the Classic theme it is in the options, on `R`.

These games are in the history and the favorites, have a playtime and start from there like N64 games.

## Covers
Put a PNG with the name of the game file next to the game, or in the folder of `menu/metadata` with its ending. For `Mega Man 2 (USA).nes` that is `Mega Man 2 (USA).png`, or `menu/metadata/nes/Mega Man 2 (USA).png`. It can have up to 158x158 pixels.

The folders are `nes`, `sfc`, `smc`, `gb`, `gbc`, `sms`, `gg`, `sg`, `chf`, `md`, `gen` and `smd`.

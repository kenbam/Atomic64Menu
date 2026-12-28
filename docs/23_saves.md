[Back to the index](./00_index.md)
# Saves

Games save to the SD card by themselves. The save has the name of the game and is in a `saves` folder next to it:

```plaintext
Nintendo 64/
├── Paper Mario (USA).z64
└── saves/
    └── Paper Mario (USA).sav
```

A Game Boy game in Atomic64 Game Boy has a save such as `Tetris.gb.atomic`, see [its page](./18_emulators.md#game-boy-and-game-boy-color).

When you rename a game, rename its save too. In the settings, **Separate saves folder** puts saves right next to the games instead.

## Older saves
Each time the menu starts a game, it keeps a copy of its save file if it changed, up to 8 for each game. To go back to one, open the game,
press `R`, and choose **Older saves**. The save you have now is copied first, so you can undo it.

This works for N64 games and for the emulators that save to the card. It does not cover 64DD disks, Controller Paks, or save states.
With **Reset restarts the game** turned on, a reset makes no copy, because the menu does not run then.

The copies are in `/menu/save_history`, one folder for each game, with names such as `007 2026-12-25 2001 K3F9ZQ.sav`: a number that
goes up, the date and time, and a checksum. They are normal save files, so you can also copy one from a PC. The menu does not offer a renamed copy.
A copy that you put back gets a new number, and keeps its date.

- A game keeps its copies when you move it to another folder. When you rename it, it starts with none, and the old ones stay on the card.
- Two files of the same game with the same name in different folders share their copies.
- If a save has the wrong size or can't be read, the menu makes no copy of it. Putting an older save back then renames the bad file to `<name>.sav.bak`.
- If power is lost while an older save is put back, the next start of the game finishes it. If the menu can't tell what the save should be,
  it doesn't start the game the first time, so that you can choose one in **Older saves**. Start the game once before you rename its file, because the copies are not found after that.
- If power is lost while a file is deleted from a FAT32 card, its short name can stay, such as `SUPERG~1.TMP`. Don't delete it, because it
  can use the same place on the card as your save. Copy the `.sav` file to a PC, let the PC check the card for errors, and copy the file back.
- If power is lost while a new save file is made on an exFAT card, the folder can be damaged. The menu then can't read all of it, and does not
  start games whose save it can't find. Let a PC check the card for errors.

## Saves from another flashcart or an emulator
Give the file the ending `.sav`: `Glover (USA).eep` becomes `Glover (USA).sav`. Put it in the `saves` folder.

The size has to be right as well. Some flashcarts pad the saves of EEPROM games with 4 kbit, and the padding has to go. For the others, a tool
such as [N64SaveConverter](https://github.com/Ninjiteu/N64SaveConverter) helps.

A save from another version of the game, or from another region, may not work.

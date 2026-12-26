[Return to the index](./00_index.md)
## Initial Setup of an SD Card

### First steps
Insert the (Micro) SD card to your PC and ensure it is properly formatted to be compatible with your flashcart.


#### Preparations for SC64

> [!TIP]
> Most (Micro) SD cards are factory formatted to FAT32 or EXFAT and don't require re-formatting.

- Download the latest `sc64menu.n64` file from the [releases](https://github.com/Polprzewodnikowy/N64FlashcartMenu/releases/) page, then put it in the root directory of your Micro SD card.
- Place your ROM files on the Micro SD card, **in any folder except the root directory `menu` folder**.
- Remove the Micro SD Card from your computer and insert it into the SC64. 

#### Preparations for OTHER supported flashcarts
- It is recommended to format the SD Card to FAT32 with the default cluster size.
- Download the latest [menu](https://github.com/Polprzewodnikowy/N64FlashcartMenu/releases/) file specific for your flashcart and place it in the expected location.
- Remove the Micro SD Card from your computer and insert it into the flashcart.


### Advanced Steps
Advanced steps are optional, which adds additional capabilities.

#### Add Emulator support
See the [Emulators](./18_emulators.md) page.

#### Add 64DD Disk support
See the [64DD](./17_64dd.md) page.

### So what could the layout of the SD card look like?
```plaintext
SD:\
│
├── sc64menu.n64
│
│
├── menu\
│   │
│   │
│   ├── 64ddipl\
│   │    ├── NDDE0.n64
│   │    ├── NDDJ2.n64
│   │    └── NDXJ0.n64
│   │    
│   └── emulators\
│        ├── neon64bu.rom
│        ├── sodium64.z64
│        ├── gb.v64
│        ├── gbc.v64
│        ├── smsPlus64.z64
│        └── Press-F.z64
│
├── (a rom).z64
├── (a rom).n64
├── (some folder with ROMs)\
        │   └── (some folder with ROMs)\
        |       └── (some supported ROM files)
        │
        ├── (some supported ROM files)
        |
        └── (some folder with 64DD disk images)\
            └── (some 64DD disk images)
```


## Save Files
All save files (whether `FlashRam`, `SRAM` or `EEPROM`) will be read from a `/saves` folder located **in the same directory as the ROM** 
and they must share the same file name, but use the `.sav` extension. `.sav` files will be created and modified whenever a ROM file saves to 
the "cartridge save memory".

```plaintext
├── (some folder with ROMs)\
    ├── a_rom.z64
    ├── b_rom_whatever.n64
    └── saves\
        ├── a_rom.sav
        └── b_rom_whatever.sav
```

### Older saves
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

### Transferring saves from an ED64
If you are transferring a file from a different flashcart, such as the ED64, you must change the file extension to `sav`. 
For example, a save file called `Glover (USA).eep` should have its extension changed to `Glover (USA).sav` to work with N64FlashcartMenu.

You may also need to pad/trim the files to their original size:
- For EEPROM 4Kbit games, remove the padding.
- For others, use a tool such as [Ninjiteu's N64SaveConverter](https://github.com/Ninjiteu/N64SaveConverter).

> [!CAUTION]
> Saves created with certain emulator versions, or created for a different ROM version (as in revisions of the same game), or region (as in between NTSC and PAL versions of a same game) may be incompatible.

[Back to the index](./00_index.md)
# Questions and problems

### Does it work with my flashcart?
It is made for the SummerCart64 and untested on other flashcarts.

### Do I need an Expansion Pak?
No, but it is worth having. Without it there are no cheats, no 64DD, no 3D boxes and start scene, and no looks other than Classic. Two of the
screensavers need it as well, and a background picture often doesn't fit in memory. The covers in grids and in Discover are less sharp. With many games on the card, a manual or a long text file may not open.

### A ROM hack doesn't start or doesn't save
Many hacks need an Expansion Pak, and some only work in emulators. Old ones may need another CIC or save type, see [options of a ROM](./12_rom_configuration.md).

### Discover doesn't work, and the lists show file names
The menu makes a [list of your games](./31_file_browser.md#the-list-of-your-games) when it starts. Wait until the line at the bottom stops counting.
If it says "Not all games fit", the card has more than the list can take: 8,192 games, or about 1,000 without an Expansion Pak. They still start from **Files**.
If Discover says that the list is too large without an Expansion Pak, delete `menu/library.idx`, and the menu makes a list with as many games as fit. Favorites, playtime and playlists stay. Your own texts from `menu/my-texts` are gone from the list then. If the Expansion Pak is only out for now, leave the file: the list works again with it.
If `menu/games.idx` is missing on the card, games only have the names of their files. It is in the package of the menu.

### The playtime of a game is far too long
You turned the console off without going back to the menu, and the original firmware can't tell the menu when. Press reset first, or install the [firmware that counts in the cartridge](../README.md#the-cartridge-counts-your-playtime). With that firmware, a USB cable that stayed connected can also be the reason.

### All my ROMs are ZIP files
The menu can take a file out of a ZIP, but not play from it. This takes all of them out at once, in PowerShell on Windows, in the folder with the ZIP files:

```powershell
Get-ChildItem -Filter *.zip | ForEach-Object { Expand-Archive $_.FullName -DestinationPath . }
```

### macOS put files that start with `._` on the card
Run `dot_clean -m /Volumes/<name of the card>`.

### I changed config.ini by hand and now something is wrong
Delete `menu/config.ini`. The menu makes a new one with the settings it had at first.

### The menu stops at every start
Hold `Z` on the first controller while you turn the N64 on, until the menu is there. This safe start has the Classic look and the top folder, without your background picture, music
and font. Discover and many playlists stay empty, because the list of your games is not read. Your settings stay as they are. Choose another look, another song or no background picture in the settings, then turn the N64 off and on.
If it still stops, press `R` in the settings to reset them. Holding `Z` while you press reset does the same, unless reset restarts the game.

### The menu says that a folder is damaged
That can happen when power is lost, or the card is pulled out, while something is written to it. The menu shows the files it can still find in this folder.
Put the card in a PC and let it check for errors. In Windows, right-click the card in Explorer, then **Properties**, **Tools**, **Check**. On macOS, use **First Aid** in Disk Utility.
Copy the files that matter to you to the PC first.

### The menu says "Card nearly full" or "SD card full"
Less than 100 MB are free, or nothing at all. New saves, backups and your playtime need room there, so delete something on a PC. To see how much is free, press `Start` and choose **About** and **The flashcart**. That is what was free when the menu started.

### The menu says "Weak power supply"
The SC64 gets less than 3.0 volts, where an N64 should give it 3.3. The N64 can crash then, and a save can get lost. Try another power supply and clean the contacts of the cartridge. To see the voltage, press `Start` and choose **About** and **The flashcart**.

### The menu says that my font can't be used
`menu/custom.font64` replaces the font of the menu. It has to come from the `mkfont` of the libdragon that this menu is built with. If the file is damaged or from another version, the menu uses its own font. That also happens with a font made with `--compress 2` or `3`, so use `0` or `1`. Copy the font again, or delete it.

Without an Expansion Pak, the font can have 64 KB, measured with `--compress 0`. That is enough for Latin letters.

### Letters are missing in the names of files
The font has English and Western European letters. Others may not show.

### Loading a game takes long
Format the card as exFAT with clusters of 128 KB. The first start of a game can take a little longer, because the menu makes its save file.

### Can the N64 be turned on straight into a game?
**Reset restarts the game** in the settings starts the last game again when you press reset. To get back to the menu, turn the console off and on.
With a USB cable connected, the last game also starts again after the console was off.

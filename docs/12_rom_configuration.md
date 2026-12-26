[Back to the index](./00_index.md)
# Options of a ROM

The menu knows the save type and the CIC of every known game, so most people never need this page. For a hack or homebrew that saves
the wrong way or stays black, open the game, press `R` and choose **Advanced**.

Many old hacks were changed to use CIC 6102 and another save type. For those, set both by hand.

The choice is in the file `<ROM name>.ini` next to the game. Delete this file to go back to automatic.

## Homebrew
Homebrew names its save type in the [homebrew header](https://n64brew.dev/wiki/ROM_Header#Advanced_Homebrew_ROM_Header), and the menu uses it.

## CIC type
The Checking Integrated Circuit [CIC](https://n64brew.dev/wiki/Checking_Integrated_Circuit) was a physical security chip used by retail Nintendo 64 game cartridges that prevented unlicensed and pirated game cartridges from running and used in conjunction with the [PIF](https://n64brew.dev/wiki/PIF-NUS). 

> [!WARNING]
> Changing the CIC type to an unsupported one may result in a blank screen for that particular ROM until you manually delete the override file!

For more detailed information regarding the various CIC chips, please visit [micro-64.com's game CIC database](http://micro-64.com/database/gamecic.shtml).

## Save type
Games that have been programmed to include an internal save system might use various types of chips, methods and sizes.

> [!WARNING]
> Using the wrong save type can cause unwanted behaviors on games and/or corrupt existing ones!

For more detailed information regarding the various saving methods, please visit [micro-64.com's game save database](http://micro-64.com/database/gamesave.shtml)

## TV type
All ROMs are generally programmed to work with a single type of television output setting, whether it's NTSC, PAL or MPAL or their multiple variants. Forcing the region will generally make the ROM work on your display, however:

1. Be aware that not every CRT from the 1990s and 2000s is compatible with both NTSC and PAL standards.
2. Be aware that flat TVs from late 2010s-2020s might have other issues, such as when a game changes its internal resolution during gameplay (i.e. Resident Evil 2 with Expansion Pak).
3. Expect potential side effects:
   - Speed issues
   - Audio/visual desynchronization
   - Other unexpected/unwanted behaviors

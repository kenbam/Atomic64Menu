[Back to the index](./00_index.md)
# Options of a ROM

The menu knows the save type and the CIC of every known game, so most people never need this page. For a hack or homebrew that saves
the wrong way or stays black, open the game, press `R` and choose **Advanced**.

Many old hacks were changed to use CIC 6102 and another save type. For those, set both by hand.

The choice is in the file `<ROM name>.ini` next to the game. Delete this file to go back to automatic.

## Homebrew
Homebrew names its save type in the [homebrew header](https://n64brew.dev/wiki/ROM_Header#Advanced_Homebrew_ROM_Header), and the menu uses it.

## CIC type
The [CIC](https://n64brew.dev/wiki/Checking_Integrated_Circuit) is the lockout chip of a cartridge. With the wrong one the screen stays black.
Turn the console off, delete the `.ini` file of the ROM, and try another. [List of games and their CIC](http://micro-64.com/database/gamecic.shtml)

## Save type
The kind of memory the cartridge had for saves. The wrong type can damage a save you already have, so copy it first.
[List of games and their save type](http://micro-64.com/database/gamesave.shtml)

## TV type
Games are made for NTSC, PAL or MPAL. Another type often gives a picture on your TV, but the game can run too fast or too slow, and sound and
picture can drift apart. Many tube TVs show only one of them.

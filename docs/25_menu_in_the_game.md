[Back to the index](./00_index.md)
# Back to the menu from a game

Hold `R`, `Z` and `Start` for half a second in a running game. A panel of dark glass opens over the picture:

- **Continue** goes on with the game. `B` does the same.
- **Suspend** keeps your place, so that you can switch the console off. In most games it is experimental, see below.
- **Exit to menu** starts the menu, as the reset button would. Progress since your last save in the game is lost.

While the game saves, the panel doesn't open, because leaving then would keep half a save. It takes about a second until the
save is on the SD card. Keep holding the buttons, and the panel opens after that.

A real Controller Pak can't be checked, so don't exit while a game saves to one.

This needs a SummerCart64 and an Expansion Pak.

## Suspend a game
Choose `Suspend` in the panel. The menu starts and writes your place in the game to the SD card. Leave the console on until it says
that you can switch it off. If the game just goes on, try again in a moment. It takes 9 MB on the card, one place per game for each [player](./24_players.md).

The next time, the page of the game has `Continue`. Once you went on from there, the game starts from the beginning again, and the
place is in the options as `Continue from`.

- It is experimental in every game but Super Mario 64 (USA), the only one that is known to go on after a power off on a console. Others may stop or look wrong when they go on. Then start the game from the beginning, with your last save.
- Your place is not a save. Save in the game too.
- The game runs on for a second first. If it writes to a Controller Pak, the menu waits for the end, or says that it isn't
  possible right now.
- If the game saved after you suspended it, the menu asks before you go back, because the game may replace the newer save.
- Games larger than 43 MB don't have it, the memory of the SummerCart64 is too small for both.
- The same for a Controller Pak: the menu can't know what is newer on it, so it asks each time when the game can use one. The save
  history has no copies of a pak.
- It works with the same ROM file and with the Expansion Pak only. The menu compares the size and 256 pieces of the file, so it can miss a
  small change between them in a file of the same size.
- An update of the menu can make a suspended game unusable until the older menu is back. Finish it before you update.
- Suspending again replaces the older place. The panel says so if you started from the beginning.
- The place goes to the player who started the game, even if the list of players is damaged. If the folder of that player is no
  longer on the card, the menu says so and puts the place in `menu/places without player`, in a folder with the same name. To use
  it, move the file to a folder `suspended` in the folder of the player.

## If the panel says that the SD card was removed
What you saved since then is only in the memory of the SummerCart64, and putting the card back doesn't change that. It is gone
when you start another game or turn the console off. Leave the console on, connect the SummerCart64 to a computer, and run
`sc64deployer download save game.sav`. Then turn the console off and copy the file over the save of the game on the card.
The panel can't notice a card that is still there but can't be written. Watch the LED: it blinks for each save on the card.

## Turn it on for a game
Not every game works with it, so it is only on for games that were tested on a console. For another game, open its page,
press `R`, and choose `Advanced` > `Menu in the game`. If the game doesn't start or shows a wrong picture, turn it off again.
The choice is `in_game_panel` in the `.ini` file of the ROM.

It is always off for:
- Games started with cheats or a mod.
- 64DD disks.
- Emulators, except for NES games in the Atomic64 NES that comes with the menu. There it is always on.
- Games larger than 63 MB.
- Games made with RDK or libdragon.

## Credits
The idea and much knowledge about how to do this on a real console come from the save states for the SummerCart64 by
John Steinmeyer (https://github.com/john-steinmeyer/sc64-savestates), with a contribution by drumstix576, in a fork of N64FlashcartMenu by Mateusz Faderewski (Polprzewodnikowy) and
contributors, under the AGPL-3.0. The parts of `src/suspend/resident` that suspend a game are changed versions of its code. The way it gets into a game is based on work by Jay Oster (Parasyte).

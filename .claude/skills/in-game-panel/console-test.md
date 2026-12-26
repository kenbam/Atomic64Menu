# Try the panel on the console, 30 minutes

You need a SummerCart64, the Expansion Pak, and a controller with nothing in its slot. Virtual paks are off.
Write down what stops, looks wrong, or never opens, with the game and what was on the screen.

## Before, 5 minutes

1. Turn the console off and copy all `saves` folders and `cpak_saves` from the SD card to the computer.
2. Put the test build of the menu on the card.
3. Copy the folder `Panel test` to the card: Super Mario 64, Extreme-G, Ocarina of Time, Paper Mario, Rogue Squadron. Next to
   each ROM is a file with the same name, ending in `.ini`, that says `in_game_panel=1`. The folder gets its own saves, so your
   real ones aren't touched.

Holding means R, Z and Start together until the panel opens. That takes half a second, or a second longer after a save.

## 1. Does it open, and does the game survive? 12 minutes

1. Super Mario 64, 8 minutes: get the first star and save. Open the panel and continue 20 times along the way: in the level, in the
   castle, in a menu, with music, and while a level loads.
2. Extreme-G, 4 minutes: open and continue 5 times, in a menu and in a race.

The picture, the sound and the controls have to go on as before. If the panel never opens in either game, stop here. If a game crashes
or looks wrong some time after Continue, note how long after.

## 2. Is the save there after Exit? 8 minutes

1. Super Mario 64 is still running. Exit from the panel, start it again, and look for the star.
2. Ocarina of Time: make a new file, wait 5 seconds, exit, start again, and look for the file.
3. Rogue Squadron: exit 5 times, from a flight, the hangar and the intro. Each time the menu has to come up with sound.
4. In any game, open the panel and press the reset button of the console. The menu has to start.

## 3. What if it is opened during a save? 5 minutes

1. Paper Mario: make a new file. Start holding right after you confirm its name, and keep holding. The panel has to stay shut for more
   than a second, then open. Exit, start again. The file has to be there and has to start.
2. Do the same with a second file, and let go before the panel opens. The game has to go on as if nothing happened.

## After

Turn the console off. Copy the folder `Panel test/saves` to the computer. A game that passed everything can go into `tested_games.c`.
If anything failed, leave the panel off for all games.

Don't take the SD card out while the console is on, and don't use a game that saves to a Controller Pak.

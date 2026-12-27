# Try the panel on the console, 35 minutes

You need a SummerCart64, the Expansion Pak, and a controller with nothing in its slot. Virtual paks are off.
Write down what stops, looks wrong, or never opens, with the game and what was on the screen.

## Before, 5 minutes

1. Turn the console off and copy all `saves` folders and `cpak_saves` from the SD card to the computer.
2. Put the test build of the menu on the card.
3. Copy the folder `Panel test` to the card: Super Mario 64, Extreme-G, Ocarina of Time, Paper Mario, Rogue Squadron. Next to
   each ROM is a file with the same name, ending in `.ini`, that says `in_game_panel=1`. The folder gets its own saves, so your
   real ones aren't touched.

Holding means R, Z and Start together until the panel opens. That takes half a second, or a second longer after a save.

The panel is a dark box in the middle with "CONTINUE" and "EXIT TO MENU", and a blue bar on the chosen row. B also continues.
Below the rows it says "UNSAVED PROGRESS IS LOST." and "WAIT WHILE THE GAME SAVES TO A CONTROLLER PAK." It has to be readable
on the TV from where you sit.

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

## 4. Does the memory of the cartridge survive a restart? 3 minutes

A suspended game would wait there until the menu writes it to the SD card. No game is involved.

1. Copy `cart_memory.z64` to the card, start it in the menu and press A. It fills 8 MB, restarts and compares, 5 times, about
   10 seconds each. The screen is black in between. At the end it says "PASSED. The memory kept everything."
   If the menu comes up in between, start the file again, and it goes on with the count.
2. Press A once more. This time the menu starts. Start the same file again right away. It should say "PASSED. It was kept through
   the menu too." Wrong words are possible here if the menu was open for longer, because it loads covers into the same memory.
3. If anything says "FAILED" or "NOT kept", take a picture of the screen. The reset button goes back to the menu.

## After

Turn the console off. Copy the folder `Panel test/saves` to the computer. A game that passed everything can go into `tested_games.c`.
If anything failed, leave the panel off for all games.

Don't take the SD card out while the console is on, and don't use a game that saves to a Controller Pak.

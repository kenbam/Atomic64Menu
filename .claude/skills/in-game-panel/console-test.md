# Try the panel on the console, 35 minutes

You need a SummerCart64, the Expansion Pak, and a controller with nothing in its slot. Virtual paks are off.
Write down what stops, looks wrong, or never opens, with the game and what was on the screen.
Don't take the SD card out while the console is on, and don't use a game that saves to a Controller Pak.
The main thing comes first, so you can stop after any part.

## Before, 5 minutes

1. Turn the console off and copy all `saves` folders, `cpak_saves` and `sc64menu.n64` from the SD card to the computer.
2. Put the test build of the menu on the card, as `sc64menu.n64`, and `cart_memory.z64` for part 5.
3. Copy the folder `Panel test` to the card: Super Mario 64, Extreme-G, Ocarina of Time, Paper Mario, Rogue Squadron. Next to
   each ROM is a file with the same name, ending in `.ini`, that says `in_game_panel=1`. The folder gets its own saves, so your
   real ones aren't touched.

Games suspended with an earlier test build can't go on with this one. Start them from the beginning.

Holding means R, Z and Start together until the panel opens. That takes half a second, or a second longer after a save.

The panel is a dark box in the middle with "CONTINUE", "SUSPEND" and "EXIT TO MENU". B also continues. SUSPEND says "KEEPS YOUR
PLACE.", EXIT TO MENU says "UNSAVED PROGRESS IS LOST.", and both say "NOT WHILE THE GAME SAVES TO A CONTROLLER PAK." It has to be
readable on the TV from where you sit.

## 1. Can you switch off and go on? 8 minutes

1. Super Mario 64: start a new file and play until you can walk. Open the panel and continue 5 times. The picture, the sound and
   the controls have to go on as before. If the panel never opens, try Extreme-G. If it doesn't open there either, stop here.
2. Remember where Mario stands. Open the panel and choose SUSPEND. If it says "NOT POSSIBLE RIGHT NOW.", try again in a moment.
3. The menu has to come up and say "The game is suspended." Only then turn the console off, for 10 seconds.
4. Turn it on, open the game and press A for Continue. Mario has to stand in the same place, with picture, sound and controls.
5. Play for a minute, then do steps 2 to 4 once more, with music or in a level.

If the place is lost or damaged, do part 5 next.

## 2. Is the save there after Exit? 7 minutes

1. Super Mario 64: get the first star and save. Exit from the panel, start the game again, and look for the star.
2. Ocarina of Time: make a new file, wait 5 seconds, exit, start again, and look for the file.
3. Rogue Squadron: exit 3 times, from a flight, the hangar and the intro. Each time the menu has to come up with sound.
4. In any game, open the panel and press the reset button of the console. The menu has to start.

## 3. Does the game survive it often? 6 minutes

1. Super Mario 64: open and continue 15 times, in the castle, in a menu, with music, and while a level loads.
2. Extreme-G: open and continue 5 times, in a menu and in a race.

If a game crashes or looks wrong some time after Continue, note how long after.

## 4. What if it is opened during a save? 5 minutes

1. Paper Mario: make a new file. Start holding right after you confirm its name, and keep holding. The panel has to stay shut for more
   than a second, then open. Exit, start again. The file has to be there and has to start.
2. Do the same with a second file, and let go before the panel opens. The game has to go on as if nothing happened.

## 5. Does the memory of the cartridge survive a restart? 3 minutes

A suspended game waits there until the menu writes it to the SD card. No game is involved.

1. Start `cart_memory.z64` in the menu and press A. It fills 8 MB, restarts and compares, 5 times, about 10 seconds each.
   The screen is black in between. At the end it says "PASSED. The memory kept everything."
   If the menu comes up in between, start the file again, and it goes on with the count.
2. If anything says "FAILED" or "NOT kept", take a picture of the screen. The reset button goes back to the menu.

## After

Turn the console off. Copy the folder `Panel test/saves` to the computer. A game that passed everything can go into `tested_games.c`.
If anything failed, leave the panel off for all games. To go back, put your old `sc64menu.n64` on the card again.

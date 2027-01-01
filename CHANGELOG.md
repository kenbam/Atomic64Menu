# Changelog

## Next version

- **Menu in the game**
	- The panel over a running game is dark glass now, with larger and smoother letters, and a light that moves to the selected row.
	- 1080 Snowboarding can be suspended. The graphics chip never looked finished in this game, so Suspend always said "Not possible now", and the panel took long to open.
	- When a game can't be suspended, the message says why.
	- It is one setting for all N64 games now, and off at first. Turn on `Menu in the game` in the settings. The choice on the page of each game is gone.

- **Genesis**
	- Hold Z, R and Start in a game to save where you are, and to go back there. Your place is on the SD card, so you can switch the console off. The page of the game has "Continue" then.
	- "Exit" on the same panel goes back to the menu.
	- The picture no longer tears, and the introduction of Gunstar Heroes looks right.
	- Games of more than 2 MB save, such as Phantasy Star IV, Beyond Oasis and World Series Baseball.
	- Sonic 3 & Knuckles in one file saves too.
	- NBA Jam and NFL Quarterback Club save. NBA Jam Tournament Edition, NFL Quarterback Club, its '96 version and College Slam no longer refuse to start.
	- Many games run much more smoothly. Columns, Shadow of the Beast, Battletoads & Double Dragon and Super Volleyball left out most of their pictures and now leave out next to none. Darius, Raiden Trad, FIFA Soccer 96, Air Buster, Gunstar Heroes, Contra: Hard Corps, Virtua Fighter 2, Toy Story, Road Rash 3, Mean Bean Machine, Streets of Rage 3 and Saturday Night Slam Masters run better too. Greatest Heavyweights shows its boxers. OutRunners and OutRun are still slow.
	- Contra: Hard Corps leaves out far fewer pictures, also at the boss on the highway.
	- The second controller is the second player.
	- Thunder Force IV (Lightening Force) no longer runs too fast with a torn picture. OutRun leaves out far fewer pictures.
	- Shadows, highlights and scrolling by columns are drawn, and games with a narrow picture fill the screen.
	- Buck Rogers starts, and NHL 96 no longer stops with an error. Both save, and so do other games whose header doesn't name their battery: Might and Magic II, PGA Tour Golf, College Football USA 96, NHL 98, Madden NFL 98 and NBA Live 98. Starflight and NFL Football '94 have a save file now too, but saving in them is untested.

- **Menu**
	- One wrong bit in the console's memory can no longer stop the menu with "RSP crash" while music plays.

- **SNES**
	- Pilotwings, F-Zero and Super Mario Kart run faster. On a console, F-Zero now holds full speed in its slowest five seconds, Pilotwings went from 73 to 91 percent there, and Super Mario Kart from 82 to 87.

- **Controller Paks**
	- Your own saves also come back after a virtual pak on some third-party Controller Paks. The menu said "This is a different Controller Pak" there.

- **NES**
	- Games with 16 or 32 KB of battery memory save all of it. Romance of the Three Kingdoms II can be saved, and the Japanese Final Fantasy I & II keeps its two games apart. Saves you already have still load.

## 1.4.0

- **Game Boy**
	- The download has an emulator for Game Boy and Game Boy Color: Atomic64 Game Boy. Games save by themselves. If you use gb64 already, it stays your emulator until you choose the other one in the settings, and each keeps its own saves.

- **Genesis**
	- Games of 3 and 4 MB play.
	- Lists and grids show Genesis games as a Genesis cartridge.
	- Games with a battery save, such as Sonic The Hedgehog 3, Phantasy Star II and Shining Force.
	- Water in the Sonic games and other changes of color in the middle of the picture look right.
	- More than 20 games that showed nothing or stopped now play, among them Shining Force, NBA Jam, Mercs and Pac-Man 2. Sports games of Electronic Arts are no longer too dark.

- **NES**
	- The emulator is now called Atomic64 NES. It is based on Neon64 2.0 by Adam Gashlin. Your saves and the name of the file stay the same.
	- Games no longer freeze after a few seconds on the Analogue 3D.
	- Punch-Out!! (Golf Tournament) no longer stops after a few seconds. Kaijuu Monogatari, the Japanese Holy Diver and the Nantettatte!! Baseball cartridges with a small one in them play.
	- Backgrounds and timers of Namco 163 games are right in more places.
	- Old copies of MMC5 games save. Games with 32 KB of battery memory start, and say that they can't be saved yet.

- **SNES**
	- Mega Man X2 and X3 play. They need an Expansion Pak for their Cx4 chip.
	- Super Mario Kart, Pilotwings, F-Zero and other games run faster, with the latest work of ironangelo.

- **Better**
	- NES games open the menu in the game: hold `R`, `Z` and `Start` for half a second, and choose Exit to menu. It needs an Expansion Pak.
	- **About this menu** says who made it and what is new in it, before the thanks.

- **Suspend a game**
	- All games that can have `Menu in the game` offer Suspend now. It is marked as experimental, except in Super Mario 64 (USA).

- **Fixed**
	- The scroll bar of a long page no longer flickers at the top while the page is at the bottom.

## 1.3.0

- **Games for other systems**
	- Lists and grids show an NES, SNES, Game Boy or Sega game as a cartridge of its system, with the name on the label. So does a folder with the name of the system.
	- Genesis games (`.md`, `.gen`, `.smd`) start in Atomic64 Genesis, a new emulator that is a work in progress. Games of more than 2 MB don't start, and games don't save.
	- SNES games show transparent layers and mosaic with an Expansion Pak, and skip pictures more evenly when they are slow.
	- NES games that change colors, scrolling or tiles in the middle of a line look right in more places.

- **Suspend a game**
	- Super Mario 64 (USA) can be suspended, so that you can switch the console off and go on later in the same place. Turn on `Menu in the game` on its page, and hold `R`, `Z` and `Start` while you play. More games follow when they have been tested.

- **Better**
	- Without an Expansion Pak, the list of your games takes about 1,000 games instead of 800.
	- Grids in Atomic and Poster scroll smoothly when the games have no covers.
	- Files and Playtime scroll more smoothly, and in Atomic the colors change more evenly while an MP3 plays.
	- The 3D box turns more smoothly while an MP3 plays.
	- The menu no longer stops for a moment when you pick up a box, or hold it closer for the first time.
	- The screensaver no longer starts while you turn a box with the stick or read one from close up.
	- The menu is built with the Reality Development Kit, the successor of libdragon. Nothing changes on the screen.

- **Fixed**
	- The setup tool can copy the Sega emulator to the card.
	- The menu no longer writes to a formatted Controller Pak when it starts or when you put one in. It used to change the first 32 bytes for a moment and put them back.
	- A virtual pak no longer starts on a Controller Pak that has less memory than its label says. Your own saves could not be put back after that.
	- Your own saves also come back after a virtual pak if a game or RESET left another part of a large Controller Pak selected.
	- Pictures on the 3D box no longer stay blurred after you looked through grids of covers.
	- The reflection of the 3D box no longer ends in a dark edge.
	- In Poster, the `C` buttons stay yellow on an orange or yellow page, and small text on red and purple is easier to read.

## 1.2.0

- **Read the label**
	- `Z` picks up the cartridge or the box, and `R` holds it closer, until you can read the label. About 300 labels have sharp scans, in a pack of their own.
	- A game without box art shows its cartridge.

- **Music player**
	- `Start` has **Music**, a list of the songs in `menu/music`.
	- Up and down change the song, and the next one follows by itself.
	- `R` plays the song in the menu from now on.
	- `Z` shows a visualizer on the whole screen.

- **Games for other systems**
	- The page of an NES, SNES, Game Boy or Sega game has the design of your theme, with the cartridge of its system.
	- It shows the buttons that are different, and how to save and get back to the menu.
	- History, Favorites, Playtime and the search show the system of these games after the name.
	- SNES games with a Super FX, SA-1, S-DD1 or Cx4 chip, which the emulator can't run, say so before you start them.

- **Better**
	- A new card starts in Atomic. If you have settings, your theme stays.
	- Grids, tabs and the bar in Poster are calmer while you hold a direction.
	- An MP3 as menu music takes less than a third of the time it took, so the menu stays smooth.
	- The grid in Atomic scrolls more smoothly, and covers appear sooner after you let go.
	- Without an Expansion Pak, about 140 KB more memory is free. Manuals open with a long list and music too.

- **Fixed**
	- Controller Paks: large ones no longer need much free memory, and playing a virtual pak keeps the other paks in a file with four.
	- When the memory runs out, the menu no longer calls a save damaged or a list too long.
	- Games start with the video settings of a console that was just switched on.
	- Discover and the search no longer change under your selection while the menu still looks for games.
	- With a slow card, the music had gaps in the first seconds.
	- The menu could stop when somebody chose a file as menu music that ends in `.mp3` but isn't one.
	- Mono songs that an older version of audioconv64 made play as menu music again. The settings say when a song has to be converted again.

## 1.1.0

- **The menu makes the list of your games by itself**
	- Discover, the search over the whole card, playlists and clean titles work without a computer. `setup_card.py` is no longer needed for them.
	- It finds games that are new, moved or gone at each start, while you use the menu. If you start a game before it is done, it goes on the next time.
	- The facts about the games come from the new file `menu/games.idx`. A list that the setup tool made keeps working.
	- Without an Expansion Pak, a list that is too large for the memory no longer stops the menu. It is not used then. If you delete `menu/library.idx`, the menu makes one with as many games as fit, about 800.

- **Warnings**
	- The menu says when the card is nearly full, also when the card has the wrong number for its free space.
	- A weak power supply can cost saves, so the menu says when the voltage is too low.

- **Better**
	- Scrolling is calmer: the selection no longer swings past its row.
	- Poster scrolls more smoothly, and covers appear sooner after files have changed.
	- The setup tool leaves out more cheats that break a game, and 13 more games have a list that was chosen by hand.

- **Fixed**
	- A stuck button on one controller no longer blocks the menu for the others.
	- In Poster, the texts of empty tabs are shorter, so they fit.
	- Without an Expansion Pak, a long text file could stop the menu.
	- When there is not enough memory for a folder, the menu says so. It said that the card needs a check.
	- The menu could halt the graphics processor in the middle of a jump, and a game would then start wrong. It was shown with a test program, and never seen in a game.

## First release

For the SummerCart64. An Expansion Pak is worth having, and the parts that need one say so.

- **Find a game**
	- Discover suggests what to play: the last game, four games for tonight, games you never started, games that came out in this month, and favorites you forgot. It counts the controllers that are plugged in.
	- The search covers the whole card and matches while you type. When one game is left, it is selected and `A` opens it.
	- Folders are lists with clean names, or grids of covers.
	- History, favorites and playtime. They stay with a game when you move or rename its file.
	- `L` picks a random game.

- **Playlists**
	- Text files with games in them, or with rules such as "racing games from 1997". A playlist can have its own colors, background and music.
	- Twelve examples work with any folders and file names.

- **The page of a game**
	- A description, players, year, trivia, how long you have played, and pictures of the box and the cartridge.
	- `Z` picks up the box or the cartridge in 3D. Turn the box around for a fact about the game. The back and the sides of the box are scans, for about 500 games.
	- `R` holds the box so close that you can read it, from side to side. This takes another 400 MB.
	- The label of a cartridge can be read in the same way.
	- The game loads while its page is open. The cartridge slides into an N64 while you wait for the rest.
	- Scanned manuals, page by page.

- **Cheats, mods and 64DD**
	- Cheats from a text file next to the game. The menu remembers what you turned on.
	- Mods and translations are applied while the game loads. The ROM on the card stays as it is, and every mod has its own save.
	- 64DD disks start like any other game. The menu finds the startup program, the cartridge game and the other disks.
	- Games for NES, SNES, Game Boy, Master System, Game Gear and Channel F start in emulators. The download has all but the one for Game Boy.

- **Saves and Controller Paks**
	- The last 8 versions of every save are kept, and an older one can be put back.
	- Controller Paks can be backed up and restored, whole or one save at a time. A game can have a virtual pak on the card.
	- A power cut or a full card keeps the old file.
	- If the SD card stops working, the menu says so and goes on if the card comes back.
	- If the card can't save that a game starts, the menu asks before it starts. Time that was played anyway is kept until the menu knows its game.
	- A damaged folder no longer stops the menu. It shows what it can read, names the folder, and says that a PC can repair it.

- **In a running game**
	- Hold `R`, `Z` and `Start` to go back to the menu without the reset button, or to suspend the game and go on another day.
	- Every game has its own switch for this, which is off for most games. It needs an Expansion Pak.

- **Players**
	- Up to 8 people can play on one console, each with their own saves, virtual paks, favorites, history and playtime. The menu asks who plays when the N64 is turned on.
	- For one player nothing changes, and all files stay where they are.
	- Somebody without a save of a game can start with a copy of another player's.

- **How it looks and sounds**
	- Three looks for the whole menu, Friday Night, Atomic and Poster. 13 color themes, background pictures, visualizers, and your own music.
	- Five screensavers: 3D Pipes, Attract Mode, Living Gradient, Mystify, and DVD Logo. Attract Mode asks now and then which game is in the box.
	- Up to 60 fps.
	- Hold `Z` while you turn the N64 on for a safe start, if a look, a picture or a song stops the menu.

- **Setting up a card**
	- Unpack one download, copy it to the card, and add your games. Box art, texts and emulators are in it, and 192 manuals are a second download.
	- `setup_card.py`, for Windows, macOS and Linux, makes the list for Discover, the search over the whole card, and playlists. The menu does that since 1.1.0. After you add games, run it again. It leaves alone what you changed.
	- Your own texts go in `menu/my-texts`, and win.

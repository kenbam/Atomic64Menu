[Back to the index](./00_index.md)
# Lists, search and Discover

## The tabs
`C-Left` and `C-Right` change between Files, History, Favorites, Playtime and Discover. In a list, left and right do the same.

- **Files** has everything on the card. `A` opens a folder, a game, a playlist, a ZIP file, a picture, a text or music.
- **History** lists the games you played last.
- **Favorites** are the games you marked with `R`.
- **Playtime** shows how long you have played each game. The bar compares it with your longest one.
- **Discover** suggests what to play.

## The list of your games
Discover, the titles in the lists and the search in the whole card use a list of your games. The menu makes it by itself. Put games on the card, turn the N64 on, and it looks at them while you use the menu.
The line at the bottom says how many it has found. The first time, 400 games take about 20 seconds with music and 2,000 a minute and a half. Without music it takes about a third of that. Discover fills up as it goes.

At each start the menu looks through the folders for games that are new, moved or gone. If you start a game before it is done, it goes on the next time.

It takes the facts from `menu/games.idx`, which comes with the menu. A game that is not in there gets the title from the name of its file.

- A file that was replaced by another one with the same name, size and time still counts as the old game. Give it another name.
- The menu lists up to 8,192 games. Without an Expansion Pak, a very large card may not fit in memory.
- Your playlists make Discover suggest some games more often, and your texts in `menu/my-texts` can change titles, but only if the [setup tool](./10_getting_started_sd.md) makes the list.
  The menu then keeps what the tool wrote and only adds new games.
- To start over, delete `menu/library.idx`.

## Lists
A game shows its title. The version or region follows in gray, and the folder when two rows would look the same. At the right is when you played it last.
`R` and **File info** shows the name of the file.

`R` also sorts the list, adds the game to the favorites, deletes a file after a question, or sets the folder to start in.

To take a file out of a ZIP, open the ZIP, open the file in it and press `A` again.

## Covers
Press `Z` for a grid of covers, and again for the list. This works in Files, History, Favorites and Playtime, and the menu remembers it. `C-Up` and `C-Down` move by a page.

Folders and games without a cover show their name. A folder with few covers stays a list. A playlist can ask for one or the other, until you press `Z` for the first time.

The grid is fast when the card has `menu/covers.pack`. Without the file it still works, but it reads each ROM and picture separately.
The setup tool makes this file. Run it again after adding games or box art.

## Search
Press `Start` and choose **Search...**. Type the start of any word of the name. Spaces, punctuation and accents don't matter: `MARIOKA`, `KART` and `64` all find Mario Kart 64.

Only letters that lead to a game are lit, and the cursor skips the others. Press `R` to go down to the games it found. When only one is left, it is selected and `A` opens it. Games you have played and favorites come first,
then games for the region of your console.

## Discover
Up and down change the row, left and right the game, and `A` opens it. `R` adds a game to the favorites.

- **Continue playing**: the games you played last.
- **Tonight**: four different games for as many players as there are controllers. `R` changes the number until the power is off, and `L` picks others.
- **Not played yet**: games you never started, or gave less than ten minutes. `L` picks others.
- **Came out in December**, or whatever month it is: other games each day. This needs the clock to be set.
- **Forgotten favorites**: favorites, and games with more than half an hour of playtime, that you have not played for two months.

Versions of a game for other regions count as one game. The American one is suggested, then a translation, then the European one. Games in the
playlists that come with the menu are suggested more often. Japanese games without a translation are only suggested if they are in two of them. When the setup tool makes the list, your playlists in the
folders `Playlists`, `Custom`, `Fun`, `History` and `Ranked` count too.

On the page of a game, `R` and **More like this** shows similar games and others by the same developer.

## History and playtime
The menu writes down which games you start and for how long you play. Games that you move to another folder keep their history, favorites and playtime.

The original firmware of the SummerCart64 only gives the menu a clock, and doesn't say when the console went off. So the menu writes down when a game
starts, and the time ends when the menu starts again. A game that you leave by turning the console off counts until you turn it on again, even if
that is the next day. Press reset to come back to the menu before you stop, and the time is right.

There is a [firmware](https://github.com/kenbam/SummerCart64/releases/tag/v2.20.3-playtime-timer.1) that counts in the cartridge instead. It counts every second and stores the count every 15 seconds, so you can switch the console off at any time
and lose 15 seconds at most. The menu notices it by itself, and everything else works the same without it. It is a pre-release from April 2026, and you install it like
[an official one](https://github.com/Polprzewodnikowy/SummerCart64/blob/main/docs/00_quick_startup_guide.md#firmware-backupupdate). To see if your firmware counts, press `Start` and choose **About** and **The flashcart**. The version there is 2.20.2 with both firmwares, so look at **Exact playtime**. "No" means that the menu counts with the clock, as described above. The cartridge also counts when a USB cable gives it power, so take the cable out, or press reset before you switch off.

`menu/playtime_months.txt` has how often and how long you played each game in each month. No screen shows it yet. A line is the month, the starts, the
seconds and the game: `2026-12 3 5400 NSME-00-635A2BFF8B022326`. It begins with the sessions that the menu already knew. Without a clock, or with one that is
wrong, a session only counts for the total. With the original firmware, more than four hours count as a start without time, because the console was probably off.

## Videos of a game
The page of a game shows a short video in place of the box art when the card has `menu/previews/<first digit>/<check code>.clip`. You have to make these files
yourself, in an emulator on Linux: `tools/emulator/library_test.py --clips` records them and `tools/previews/make_previews.py` converts them.

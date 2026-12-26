[Return to the index](./00_index.md)
## Menu Settings
Press `START` and choose Settings. `A` changes the selected setting, `C-Up` and `C-Down` go to another group, `B` goes back. `R` puts everything back to how it was at first, after a question. Games, saves and favorites stay, and so does the choice of where saves go.

The menu shows a theme, a visualizer or a background picture while its name is selected. `B` keeps the old one.

The settings are saved in `sd:/menu/config.ini`. A few advanced ones can only be changed in that file on a computer.

| Appearance | What it does |
| --- | --- |
| Look | How the whole menu looks. Classic is the normal one, Friday Night is a video store. Only shown with an Expansion Pak. |
| Theme | Colors of the menu. Only for Classic. |
| Background picture | A PNG from `/menu/backgrounds`, or none. Only for Classic. See [background images](./16_background_images.md). |
| Darken behind text, Darken strength | A dark area over the background picture, so that text is easy to read. |
| Shimmer on selected row | A moving light on the selected file. |
| Visualizer, style, strength | Moves with the music behind the menu. |
| 3D boxes and cartridges | `Z` on the page of a game shows its box in 3D, and a cartridge or a 64DD disk goes into the console while a game loads. Off starts games up to half a second sooner. Only shown with an Expansion Pak. |

| Sound | What it does |
| --- | --- |
| Sound effects | Off at first. See [sound](./40_sound.md). |
| Music, Music file | MP3 or WAV64 from `/menu/music`. Automatic plays `menu` or `bgm` from that folder. |

| Screensaver | What it does |
| --- | --- |
| Style | 3D Pipes and Attract Mode need an Expansion Pak. |
| Starts after | How long without a button press. |
| Logo | For the DVD logo: a PNG from `/menu/screensavers`. |
| Logo turns around at | The edge of the picture. A tube TV hides a bit of it, choose Edge of a tube TV if the logo disappears there. |

| Games and files | What it does |
| --- | --- |
| Players | Everybody who plays can have their own saves, favorites and playtime. See [players](./20_players.md). |
| Ask who's playing | Ask when the N64 is turned on. Off always starts with the first player. Only shown with two or more players. |
| Start on | The tab after turning on: Files, Discover, or the last one you used. After a game, that game is selected. |
| Start in folder | Where the file list starts after turning on. Choose it from the folders of the card. The `R` menu of the file list has it too, as Start in this folder. |
| Show hidden files | Also shows the files of the menu itself. |
| Separate saves folder | On: saves go in a `saves` folder next to the games. Off: next to each game. |
| Show saves folder | Shows those folders in the file list. |
| Reset restarts the game | The `RESET` button starts the last game again. To get to the menu, turn the console off and on. |

| Console | What it does |
| --- | --- |
| Date and time | The clock of the flashcart. See [date and time](./33_rtc_settings.md). |

If a USB cable is connected, the last game also starts again after the console was off. With a 64DD disk, the first reset gives a black screen and the second one the menu.

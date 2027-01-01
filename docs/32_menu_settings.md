[Back to the index](./00_index.md)
# Settings, looks and screensavers
Press `START` and choose Settings. `A` changes the selected setting, `C-Up` and `C-Down` go to another group, `B` goes back. `R` puts everything back to how it was at first, after a question. Games, saves and favorites stay, and so does the choice of where saves go.

The menu shows a theme, a visualizer or a background picture while its name is selected. `B` keeps the old one.

The settings are saved in `sd:/menu/config.ini`. A few advanced ones can only be changed in that file on a computer.

## Appearance

| Setting | What it does |
| --- | --- |
| Look | How the whole menu looks, see below. Only shown with an Expansion Pak. |
| Theme | Colors of the menu. Only for Classic. |
| Background picture | A PNG from `/menu/backgrounds`, or none. Only for Classic. See [background images](./16_background_images.md). |
| Darken behind text, Darken strength | A dark area over the background picture, so that text is easy to read. |
| Shimmer on selected row | A moving light on the selected file. |
| Visualizer, style, strength | Moves with the music behind the menu. The strength is how bright it is. |
| 3D boxes and cartridges | `Z` on the page of a game shows its box in 3D, and a cartridge or a 64DD disk goes into the console while a game loads. Off starts games up to half a second sooner. Only shown with an Expansion Pak. |

## Sound

| Setting | What it does |
| --- | --- |
| Sound effects | Off at first. They play when you move and choose. |
| Music, Music file | MP3 or WAV64 from `/menu/music`. See [music](./41_music.md). |

## Screensaver

| Setting | What it does |
| --- | --- |
| Style | 3D Pipes and Attract Mode need an Expansion Pak. |
| Starts after | How long without a button press. |
| Logo | For the DVD logo: a PNG from `/menu/screensavers`. |
| Logo turns around at | The edge of the picture. A tube TV hides a bit of it, choose Edge of a tube TV if the logo disappears there. |

## Games and files

| Setting | What it does |
| --- | --- |
| Players | Everybody who plays can have their own saves, favorites and playtime. See [players](./24_players.md). |
| Ask who's playing | Ask when the N64 is turned on. Off always starts with the first player. Only shown with two or more players. |
| Start on | The tab after turning on: Files, Discover, or the last one you used. After a game, that game is selected. |
| Start in folder | Where the file list starts after turning on. Choose it from the folders of the card. The `R` menu of the file list has it too, as Start in this folder. |
| Show hidden files | Also shows the files of the menu itself. |
| Game Boy emulator | gb64 or Atomic64 Game Boy. Each has its own saves, and changing this changes none of them. Only shown with both [on the card](./18_emulators.md#game-boy-and-game-boy-color). |
| Menu in the game | Hold `R`, `Z` and `Start` in an N64 game for a panel that suspends the game or goes back to the menu. Off at first. See [menu in the game](./25_menu_in_the_game.md). |
| Separate saves folder | On: saves go in a `saves` folder next to the games. Off: next to each game. |
| Show saves folder | Shows those folders in the file list. |
| Reset restarts the game | The `RESET` button starts the last game again. To get to the menu, turn the console off and on. |

## Console

| Setting | What it does |
| --- | --- |
| Date and time | The clock of the flashcart. Left and right choose a value, up and down change it. `A` saves. |

If a USB cable is connected, the last game also starts again after the console was off. With a 64DD disk, the first reset gives a black screen and the second one the menu.

## Looks
- **Classic** is the fast, plain one, and the only one without an Expansion Pak. It has 13 color themes and can show a background picture.
- **Friday Night** is a video store on a Friday evening. Games stand on a shelf with their art on the spine.
- **Atomic** is the see-through plastic of the colored consoles. It takes the color of the selected game. A new card starts with it if there is an Expansion Pak.
- **Poster** prints the names in huge letters, and the whole screen takes the color of the box.

## Screensavers
- **DVD Logo** turns around exactly at the edge of the picture, with a new color each time.
- **3D Pipes** builds up to four pipes at once. Room, colors and speed change with every scene. It needs an Expansion Pak.
- **Living Gradient** has lights that wander, in six color themes.
- **Attract Mode** shows boxes from your library. The back of a box shows the video from `/menu/previews`, if there is one. `A` opens the game,
  left and right show another one. It needs an Expansion Pak. Until the menu has a list of your games, it takes favorites and games you have played.
- **Mystify** is two polygons with a trail.
- **Random** changes every four minutes.

Without an Expansion Pak, the DVD logo runs in place of the ones that need it. A picture for the DVD logo goes in `/menu/screensavers`.
The screensaver starts on every screen, except while the menu copies, reads, or asks before it deletes. Manuals, texts and a box or cartridge that you hold close wait at least five minutes.

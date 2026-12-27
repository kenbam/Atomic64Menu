# A menu for the SummerCart64

Turn on your N64, find something to play, and start it. This menu replaces the one on your SD card and shows your games with box art, playtime, cheats, saves and suggestions. With the [firmware made for it](#the-cartridge-counts-your-playtime), the cartridge itself counts how long you play.

It only works with the [SummerCart64](https://summercart64.dev). For another flashcart, look at the [original project](https://github.com/n64brew/N64FlashcartMenu).

<p align="center"><img src="docs/images/first.webp" width="640" alt="A list of games in see-through plastic changes its color with each game. One opens, and its cartridge slides into an N64."></p>

**[Set up your SD card](docs/10_getting_started_sd.md)** · [The guide](docs/00_index.md) · [Questions and problems](docs/81_faq.md)

## Find a game

**Discover** suggests what to play: what you played last, four games for tonight, games you never started, and favorites you forgot. It counts the controllers that are plugged in.

<p align="center"><img src="docs/images/discover.webp" width="640" alt="The Discover tab. The selection moves through rows of covers, with a line about each game below."></p>

**Search** covers the whole card and matches while you type. Only letters that lead to a game are lit.

<p align="center"><img src="docs/images/search.webp" width="640" alt="Typing M, A, R on the letters of the search. The list below shrinks to the Mario games."></p>

Folders are lists with clean names, or a grid of covers with `Z`. [More about lists and search](docs/31_file_browser.md)

| A folder as a list | The same folder as covers |
| --- | --- |
| <img src="docs/images/files.webp" alt="A list of N64 games with their titles. The revision of a game is in gray."> | <img src="docs/images/covers.webp" alt="Scrolling through a grid of box art, four games in a row."> |

**History and playtime** remember what you played and for how long. **Playlists** are text files with games in them, or with rules such as "racing games from 1997". A playlist can bring its own colors, background and music. There are [ready ones](playlists/examples) to copy. [Make a playlist](docs/20_playlists.md)

| Playtime | A playlist with its own theme |
| --- | --- |
| <img src="docs/images/playtime.webp" alt="Games sorted by playtime, with a bar behind each name."> | <img src="docs/images/playlist.webp" alt="A playlist of racing games in pink and purple."> |

## The cartridge counts your playtime

Switch the N64 off in the middle of a game, and the menu still knows how long you played. For that, this project has [its own firmware](https://github.com/kenbam/SummerCart64/tree/expose-playtime-timer) for the SummerCart64. No other menu we looked at does this.

The cartridge counts the seconds of a game, and every 15 seconds it stores the count in memory that doesn't need the console's power. The next time you turn the N64 on, the menu asks for the count and adds it to the right game. At most the last 15 seconds are missing.

The firmware is optional. With the original firmware the menu only knows when a game started and when the menu came back. Press reset and wait for the menu before you switch off, and the time is right. If you switch off in the middle of a game, the time runs until you turn the N64 on again, even if that is the next day.

- **Get it:** [v2.20.3-playtime-timer.1](https://github.com/kenbam/SummerCart64/releases/tag/v2.20.3-playtime-timer.1) from April 2026. It is a pre-release, made from the original firmware 2.20.2 and later changes to it.
- **Install it:** over USB, with the [official instructions](https://github.com/Polprzewodnikowy/SummerCart64/blob/main/docs/00_quick_startup_guide.md#firmware-backupupdate). Make the backup that they describe. You go back the same way, with the file of the [official release](https://github.com/Polprzewodnikowy/SummerCart64/releases). The setup tool for the SD card never touches the firmware.
- **Check it:** press `Start` in the menu, choose **About** and **The flashcart**. **Exact playtime** says "Yes" with this firmware. "No" means that the menu counts with the clock.
- **USB counts too:** the cartridge also gets power from a USB cable. If you switch off in a game and leave the cable connected, it goes on counting.

[More about history and playtime](docs/31_file_browser.md#history-and-playtime)

## Start it

The page of a game says why to play it, who made it, and how long you have played it.

<p align="center"><img src="docs/images/game.webp" width="640" alt="The page of GoldenEye 007, with a description, players, year, playtime and box art."></p>

Press `Z` to pick up the box or the cartridge and turn it with the stick. When you press play, the cartridge goes into the console while the game loads. The box has scans of its back and sides if you want them, 170 MB for about 500 games. The front of the box and the label come from the box art on your card. All of this needs an Expansion Pak.

| Box and cartridge | The start of a game |
| --- | --- |
| <img src="docs/images/box.webp" alt="The box of Ocarina of Time turns, then changes to its gold cartridge."> | <img src="docs/images/start.webp" alt="The Paper Mario cartridge slides into an N64 while the game loads."> |

**64DD disks** start like any other game. The menu finds the startup program, the cartridge game that some disks need, and the other disks of a set. [About 64DD](docs/17_64dd.md)

<p align="center"><img src="docs/images/disk-start.webp" width="640" alt="A Mario Artist disk goes into a 64DD under an N64."></p>

**Other systems**: NES, SNES, Game Boy, Game Boy Color, Master System, Game Gear and Channel F games start in emulators that run on the N64. The setup tool gets all but the one for Game Boy, which you add yourself. [Which ones](docs/18_emulators.md)

## Change it

**Cheats** are GameShark codes in a text file next to the game. Press `Start` on the page of a game, turn on what you want, and press `Start` again to play. The menu remembers your choice. You need an Expansion Pak. [How cheats work](docs/13_datel_cheats.md)

**Mods and translations** are applied while the game loads. The ROM on the card stays as it is, and every mod has its own save. [Add a mod](docs/14_rom_patches.md)

| Cheats | Mods |
| --- | --- |
| <img src="docs/images/cheats.webp" alt="A list of cheats for Ocarina of Time. Two are turned on."> | <img src="docs/images/mods.webp" alt="Two mods for GoldenEye 007. One is turned on."> |

## Keep it

The menu keeps **the last 8 versions of every save**. If you saved at the wrong moment, put an older one back. [About saves](docs/23_saves.md)

**Up to 8 people** can play on one console, each with their own saves, favorites and playtime. The menu asks who plays when you turn the N64 on. [About players](docs/24_players.md)

**Controller Paks** can be backed up to the card and restored, whole or one save at a time. A **virtual pak** gives a game a pak of its own on the card. You still need one real pak for that. [About Controller Paks](docs/15_controller_paks.md)

| Older saves | A Controller Pak |
| --- | --- |
| <img src="docs/images/saves.webp" alt="Six older saves of a game with their dates."> | <img src="docs/images/pak.webp" alt="Three saves on a Controller Pak with their sizes."> |

**Manuals** open with `L` on the page of a game, while the music goes on. The setup tool makes them from scans you have, or from a public set. [About manuals](docs/21_game_manuals.md)

## Make it yours

**Looks** change the whole menu. **Friday Night** is a video store on a Friday evening. **Atomic** is the see-through plastic of the colored consoles, and takes the color of the game you select. **Poster** prints the names in huge letters on the color of the box. All three need an Expansion Pak.

| Friday Night | Atomic |
| --- | --- |
| <img src="docs/images/friday.webp" alt="Games on a wooden shelf like videotapes, with handwriting next to them."> | <img src="docs/images/atomic.webp" alt="A list in see-through plastic that changes its color with each game."> |
| <img src="docs/images/friday-game.webp" alt="The page of a game in Friday Night."> | <img src="docs/images/atomic-game.webp" alt="The page of a game in Atomic."> |
| <img src="docs/images/friday-discover.webp" alt="Discover in Friday Night."> | <img src="docs/images/atomic-discover.webp" alt="Discover in Atomic."> |

The fourth look is **Classic**. It has 13 color themes, background pictures, and visualizers that move with the music. [All settings](docs/32_menu_settings.md)

| Color themes | Music |
| --- | --- |
| <img src="docs/images/themes.webp" alt="The settings. The colors of the menu change while the cursor moves through the names of the themes."> | <img src="docs/images/music.webp" alt="The music player with a waveform and the position in the song."> |

<p align="center"><img src="docs/images/all-themes.webp" width="640" alt="The same list of games in all 13 color themes, each with its name."></p>

Leave it alone and a **screensaver** starts. There are five: 3D Pipes, Attract Mode with boxes from your library, Living Gradient, Mystify, and DVD Logo.

| 3D Pipes | Attract Mode |
| --- | --- |
| <img src="docs/images/pipes.webp" alt="Colored pipes grow through a dark room."> | <img src="docs/images/attract.webp" alt="Boxes of games turn in 3D, one after the other."> |

## Everything it does

**Find a game**
- [Discover](docs/31_file_browser.md#discover): the last games you played, four for tonight, games you never started, games that came out in this month, and favorites you forgot
- [Search](docs/31_file_browser.md#search) in the whole card while you type
- [Lists with clean names](docs/31_file_browser.md#lists), sorted from A to Z, Z to A, or as they are on the card, and a [grid of covers](docs/31_file_browser.md#covers)
- [History, favorites and playtime](docs/31_file_browser.md#history-and-playtime), which stay with a game when you move its file
- [Playlists](docs/20_playlists.md) you write, and playlists that fill themselves by genre, players, year, developer, series and more. Each can have its own theme, background, music and visualizer.
- [A random game](docs/11_menu_controls.md#random-games) with `L`: any, never played, hardly played, a favorite, or a surprise
- More like this: similar games, and others by the same developer
- `C-Up` and `C-Down` move by a page, and `R` has [more for the selected file](docs/11_menu_controls.md): favorites, sorting, details, and deleting
- [The menu starts](docs/32_menu_settings.md#games-and-files) on Files, on Discover or on the last tab, and in the folder you choose

**Know a game**
- [Descriptions, trivia and facts](docs/19_gamepak_boxart.md#texts) for about 450 games. Versions from other countries share them, and your own texts win. A fact is also on the back of a box, and on the screen while a game loads.
- [Box art](docs/19_gamepak_boxart.md#pictures), and the box and the cartridge in 3D
- [Manuals](docs/21_game_manuals.md), page by page, with zoom
- [Short videos](docs/31_file_browser.md#videos-of-a-game) that you make yourself

**Play it**
- Games load while their page is open
- [Cheats](docs/13_datel_cheats.md), and [mods and translations](docs/14_rom_patches.md) from IPS patches. A tool for your PC turns other patches into these.
- [64DD disks](docs/17_64dd.md), with the cartridge game or the other disks they need
- [NES, SNES, Game Boy, Game Boy Color, Master System, Game Gear and Channel F](docs/18_emulators.md) games in emulators
- [Save type, CIC and TV type](docs/12_rom_configuration.md) are set for you, and you can change them for each game
- [The reset button](docs/32_menu_settings.md#games-and-files) can start the last game again

**Keep it**
- [The last 8 versions of every save](docs/23_saves.md), and saves in a folder of their own or next to the games
- [Players](docs/24_players.md): everybody has their own saves, virtual paks, favorites, history and playtime
- [Controller Paks](docs/15_controller_paks.md): back up, restore, and copy or delete a single save
- [Virtual paks](docs/15_controller_paks.md), one for each game if you like
- [Exact playtime](#the-cartridge-counts-your-playtime) with the firmware for it

**Look and listen**
- Four [looks](docs/32_menu_settings.md#looks): Classic, Friday Night, Atomic and Poster
- 13 themes for Classic: Classic, Solarized, Gruvbox, CRT Green, Retrowave, Nord, Dracula, Amber Terminal, Ocean Teal, Monokai, One Dark, Tokyo Night and Catppuccin
- Five [screensavers](docs/32_menu_settings.md#screensavers): 3D Pipes, Attract Mode, Living Gradient, Mystify and DVD Logo with your own logo, or a random one
- [Which game is this?](docs/11_menu_controls.md#when-the-screensaver-runs) Now and then Attract Mode hides a box and asks, with a clue
- [Background pictures](docs/16_background_images.md), with a dark area behind the text if you want one, and a shimmer on the selected row
- [Music](docs/41_music.md) from MP3 and WAV64 files, for the menu or for one playlist, and a [music player](docs/41_music.md#listen-to-a-file)
- Four [visualizers](docs/41_music.md#visualizers): Bars, Pulse Wash, Sunburst and Oscilloscope, in three strengths
- [Sound effects](docs/32_menu_settings.md#sound), with their own set in Friday Night

**Look after the card**
- [A setup tool](docs/10_getting_started_sd.md) for Windows, macOS and Linux that never changes your games, saves or settings
- [An update](docs/80_update_the_menu.md) replaces one file
- Open ZIP files and take files out of them, look at pictures and texts, and show [hidden files](docs/32_menu_settings.md#games-and-files)
- See the header and the check code of a ROM, and pages about the menu, the flashcart and the console
- [Set the clock](docs/32_menu_settings.md#console) of the flashcart

Something doesn't work? [Questions and problems](docs/81_faq.md) · Want to build the menu? [Developer guide](docs/99_developer_guide.md) · [What this menu is made of](docs/90_projects_used.md)

## Fast, and tested on a real N64

A frame takes 16.6 ms at 60 frames a second, and the menu tries to have each one ready in that time. Music goes on without gaps, also on a slow card. When the power goes or the card is full while a file is written, the old version stays. A new save on an exFAT card is [the exception](docs/23_saves.md#older-saves), so FAT32 is safer. Without an Expansion Pak you get everything except cheats, the looks Friday Night and Atomic, the 3D views, and the screensavers 3D Pipes and Attract Mode.

The menu only draws what changed. It reads the card in small pieces between two frames, and music comes first.

Every version runs on a real N64 with a SummerCart64 and in an emulator before it comes out, with random button presses on thousands of screens and with a card that is far too slow. Tests on a PC cut the power at each write while an older save is kept or put back, and at the riskiest step of saving settings and playtime. A special build draws every frame twice, once only the changes and once everything, and compares them.

<!-- Gap: the numbers come from the console run of the version that is released. Fill in version and date, or leave the table out. -->
| On a real N64, version VERSION, DATE | Classic | Friday Night | Atomic |
| --- | --- | --- | --- |
| A list, at rest | | | |
| A list, holding the stick | | | |
| Discover | | | |
| Changing tabs | | | |

The numbers are frames a second, and in brackets how many frames came late. Changing tabs in Friday Night and Atomic does not reach 60, because the whole screen is new. [How it is measured](docs/99_developer_guide.md#speed)

## Get started

You need a SummerCart64, an SD card, and your own games. An Expansion Pak is worth having, but the menu runs without one.

1. Copy your games to the card, in any folders you like except `menu`.
2. Download `n64-menu.zip` from the [latest release](../../releases/latest) and unpack it on your computer.
3. With the card in the computer, open a terminal in the unpacked folder and run `python setup_card.py D:`, with the letter of your card. It needs [Python](https://www.python.org/downloads/) and nothing else. It copies the menu, the texts and some playlists, gets the box art if you want it, and prepares Discover.
4. Put the card in the SummerCart64 and turn on the N64.

[Setting up a card](docs/10_getting_started_sd.md) has every step, macOS and Linux, and a way without Python.

The menu comes without games and without the startup programs of the 64DD. Emulators are a download of their own.

## What to know before

- **Cheats** are made for one version of a game. The wrong code can crash it.
- **The pictures here** come from an emulator, frame by frame, with a made-up history.

## Thank you

[Mateusz Faderewski (Polprzewodnikowy)](https://github.com/Polprzewodnikowy) made the [SummerCart64](https://github.com/Polprzewodnikowy/SummerCart64) and wrote [N64FlashcartMenu](https://github.com/n64brew/N64FlashcartMenu), the menu that this one is based on. [Robin Jones (NetworkFusion)](https://github.com/networkfusion) built much of what it can do. Both are free and open, and without them none of this would exist.

These people have work in here too: [Suprapote](https://github.com/Suprapote), [Christopher Bonhage](https://github.com/meeq), [Víctor "IlDucci"](https://github.com/IlDucci), [Ross Gouldthorpe](https://github.com/thegouldfish), [VicesOfTheMind](https://github.com/VicesOfTheMind), [thekovic](https://github.com/thekovic), [dpranker](https://github.com/dpranker), [LuEnCam](https://github.com/LuEnCam), [XLuma](https://github.com/XLuma), [Fazana](https://github.com/FazanaJ), [Giovanni Bajo](https://github.com/rasky), [Guillermo Horacio Romero Villa](https://github.com/E1ite007), [kaylagator](https://github.com/kaylagator), [floppyD](https://github.com/floppyD), [Andrew C. Dvorak](https://github.com/acdvorak), [Jose Diaz-Gonzalez](https://github.com/josegonzalez) and [john-steinmeyer](https://github.com/john-steinmeyer). Thanks to [everybody else who helped N64FlashcartMenu](https://github.com/n64brew/N64FlashcartMenu/graphs/contributors), and to the people who build their own menus from it, such as [SummerStation64](https://github.com/Kerillian0/SummerStation64), [N64ever](https://github.com/bjerreman/N64FlashcartMenu-N64ever) and [TheLeggett's](https://github.com/TheLeggett/N64FlashcartMenu).

And to those whose work this menu runs on or learns from:

- [libdragon](https://github.com/DragonMinded/libdragon), which makes writing for the N64 a pleasure, and the [N64brew Wiki](https://n64brew.dev), which explains the rest.
- [ares](https://github.com/ares-emulator/ares) for the list of what each game saves to, and [gopher64](https://github.com/gopher64/gopher64), in which every screen is tested.
- Box art: [n64-flashcart-menu-metadata](https://github.com/n64-tools/n64-flashcart-menu-metadata) and [libretro-thumbnails](https://github.com/libretro-thumbnails/Nintendo_-_Nintendo_64).
- Facts about the games: Wikipedia, [libretro-database](https://github.com/libretro/libretro-database), [OpenVGDB](https://github.com/OpenVGDB/OpenVGDB), [TheGamesDB](https://thegamesdb.net), GameFAQs and MobyGames. The texts were written for this menu with the help of AI.
- Cheats: [Project64](https://github.com/project64/project64) and everybody who found the codes in its files.
- Manuals: the people who scanned [these 205](https://archive.org/details/Nintendo64Manuals_201812).

This is a separate project with its own direction. Please bring questions about it here and not to them.

## License

The menu is under the [GNU Affero General Public License](LICENSE.md). It is a personal project and doesn't take contributions, but you are welcome to use, change and share it.

Libraries, fonts, sounds and data have their own licenses: [Projects and data this menu uses](docs/90_projects_used.md).

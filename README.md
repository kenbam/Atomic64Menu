# Atomic64Menu

A menu for the SummerCart64. Turn on your N64, find something to play, and start it. It replaces the menu on your SD card and shows your games with box art, playtime, cheats, saves and suggestions. With the [firmware made for it](#the-cartridge-counts-your-playtime), the cartridge itself counts how long you play.

It is made for the [SummerCart64](https://summercart64.dev) and untested on other flashcarts.

<p align="center"><img src="docs/images/first.webp" width="640" alt="A list of games in see-through plastic changes its color with each game. One opens, and its cartridge slides into an N64."></p>

This is Atomic, the look it starts with. There are three [others](#make-it-yours).

**[Get it](#get-started)** · [Set up your SD card](docs/10_getting_started_sd.md) · [Everything it does](#everything-it-does) · [The guide](docs/00_index.md) · [Questions and problems](docs/81_faq.md)

Atomic64Menu is its own project. The looks, Discover, the playtime tracking, the 3D boxes and cartridges, the manuals and the players were all made here. It is based on [N64FlashcartMenu](https://github.com/n64brew/N64FlashcartMenu) by Mateusz Faderewski ([Ko-fi](https://ko-fi.com/polprzewodnikowy)), who also made the SummerCart64, and Robin Jones ([Ko-fi](https://ko-fi.com/networkfusion)). [Everybody else to thank](#thank-you)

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

Switch the N64 off in the middle of a game, and the menu still knows how long you played. For that, this project has [its own firmware](https://github.com/kenbam/SummerCart64/tree/expose-playtime-timer) for the SummerCart64.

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

Press `Z` to pick up the box or the cartridge and turn it with the stick. When you press play, the cartridge goes into the console while the game loads. The box has scans of its back and sides, for about 500 games. The front of the box and the label come from the box art on your card. All of this needs an Expansion Pak.

Hold it closer with `R`, until you can read the small print on the back of the box or on the label. The scans for that take another 400 MB for the boxes and 180 MB for about 300 labels. [About the scans](docs/19_gamepak_boxart.md#scans-to-read)

<p align="center"><img src="docs/images/label.webp" width="640" alt="The cartridge of GoldenEye 007 comes closer until its label fills the screen, and the view moves down to the small print."></p>

| Box and cartridge | The start of a game |
| --- | --- |
| <img src="docs/images/box.webp" alt="The box of Ocarina of Time turns, then changes to its gold cartridge."> | <img src="docs/images/start.webp" alt="The Paper Mario cartridge slides into an N64 while the game loads."> |

**64DD disks** start like any other game. The menu finds the startup program, the cartridge game that some disks need, and the other disks of a set. [About 64DD](docs/17_64dd.md)

<p align="center"><img src="docs/images/disk-start.webp" width="640" alt="A Mario Artist disk goes into a 64DD under an N64."></p>

**Other systems**: NES, SNES, Game Boy, Game Boy Color, Master System, Game Gear, Genesis and Channel F games start in emulators that run on the N64. They come with the download, the one for Game Boy after version 1.3.0. [Atomic64 Game Boy](https://github.com/kenbam/Atomic64GameBoy) and [Atomic64 Genesis](https://github.com/kenbam/Atomic64Genesis) are new, and the one for Genesis is a work in progress. [Which ones](docs/18_emulators.md)

## Change it

**Cheats** are GameShark codes in a text file next to the game. Press `Start` on the page of a game, turn on what you want, and press `Start` again to play. The menu remembers your choice. You need an Expansion Pak. [How cheats work](docs/13_datel_cheats.md)

**Mods and translations** are applied while the game loads. The ROM on the card stays as it is, and every mod has its own save. [Add a mod](docs/14_rom_patches.md)

| Cheats | Mods |
| --- | --- |
| <img src="docs/images/cheats.webp" alt="A list of cheats for Ocarina of Time. Two are turned on."> | <img src="docs/images/mods.webp" alt="Two mods for GoldenEye 007. One is turned on."> |

## Keep it

The menu keeps **the last 8 versions of every save**. If you saved at the wrong moment, put an older one back. [About saves](docs/23_saves.md)

**Controller Paks** can be backed up to the card and restored, whole or one save at a time. A **virtual pak** gives a game a pak of its own on the card. You still need one real pak for that. [About Controller Paks](docs/15_controller_paks.md)

| Older saves | A Controller Pak |
| --- | --- |
| <img src="docs/images/saves.webp" alt="Six older saves of a game with their dates."> | <img src="docs/images/pak.webp" alt="Three saves on a Controller Pak with their sizes."> |

**Up to 8 people** can play on one console, each with their own saves, favorites and playtime. The menu asks who plays when you turn the N64 on. [About players](docs/24_players.md)

| Who's playing? | The same in Poster |
| --- | --- |
| <img src="docs/images/players.webp" alt="Who's playing? Four squares in different colors, each with the name of a player."> | <img src="docs/images/players-poster.webp" alt="The same question in Poster, with the names in large letters."> |

**Manuals** open with `L` on the page of a game, while the music goes on. You can [download 192 of them](docs/21_game_manuals.md#get-the-manuals), or make them from scans you have. [About manuals](docs/21_game_manuals.md)

| The manual of a game | Turning pages and zooming in |
| --- | --- |
| <img src="docs/images/manual-page.webp" alt="The first page of a manual, on the whole screen."> | <img src="docs/images/manual.webp" alt="Turning the pages of a manual, then zooming in and moving around on a page. The manual was made for this clip."> |

## Make it yours

**Looks** change the whole menu. **Atomic** is the see-through plastic of the colored consoles. It takes the color of the game you select, and a new card starts with it. **Friday Night** is a video store on a Friday evening. **Poster** prints the names in huge letters on the color of the box. **Classic** is the fast, plain one. All but Classic need an Expansion Pak. [All settings](docs/32_menu_settings.md)

| Atomic | Friday Night | Poster |
| --- | --- | --- |
| <img src="docs/images/atomic.webp" alt="Atomic: a list in see-through plastic that melts from one color to the next with each game, then Discover."> | <img src="docs/images/friday.webp" alt="Friday Night: games on a wooden shelf like videotapes, then Discover."> | <img src="docs/images/poster.webp" alt="Poster: huge letters on the color of the box. The whole screen changes with each game, then Discover."> |
| <img src="docs/images/atomic-game.webp" alt="The page of a game in Atomic."> | <img src="docs/images/friday-game.webp" alt="The page of a game in Friday Night."> | <img src="docs/images/poster-game.webp" alt="The page of a game in Poster."> |
| <img src="docs/images/atomic-discover.webp" alt="Discover in Atomic."> | <img src="docs/images/friday-discover.webp" alt="Discover in Friday Night."> | <img src="docs/images/poster-discover.webp" alt="Discover in Poster."> |

<details>
<summary>More of Atomic</summary>

| | |
| --- | --- |
| <img src="docs/images/atomic-files.webp" alt="A list of games in Atomic. The frame is blue for Mario Kart 64, with its cover and a short text on the right."> | <img src="docs/images/atomic-covers.webp" alt="A grid of covers in Atomic, with StarCraft 64 selected. The frame is purple."> |
| <img src="docs/images/atomic-page.webp" alt="The page of Mischief Makers in Atomic. The frame is yellow."> | <img src="docs/images/atomic-options.webp" alt="The options of Paper Mario in Atomic, with the frame in orange."> |
| <img src="docs/images/atomic-cheats.webp" alt="The cheats of GoldenEye 007 in Atomic, in a red frame."> | <img src="docs/images/atomic-start.webp" alt="The Start menu over a list of games, in a gray frame."> |
| <img src="docs/images/atomic-playtime.webp" alt="Games sorted by playtime in Atomic, with the hours behind each name."> | <img src="docs/images/atomic-favorites.webp" alt="The favorites in Atomic, with Super Smash Bros. selected."> |
| <img src="docs/images/atomic-search.webp" alt="The search in Atomic, with the letters M, A and R typed and the Mario games below."> | <img src="docs/images/atomic-settings.webp" alt="The settings in Atomic, in a gray frame. The look is Atomic."> |
| <img src="docs/images/atomic-music.webp" alt="The music player in Atomic, in a purple frame, with the position in the song."> | <img src="docs/images/atomic-players.webp" alt="Who's playing? Four squares in different colors with a name each, in Atomic."> |

</details>

<details>
<summary>Atomic in motion</summary>

| | |
| --- | --- |
| <img src="docs/images/atomic-grid.webp" alt="Moving over a grid of covers in Atomic. The color of the frame changes from game to game and ends in gray."> | <img src="docs/images/atomic-picker.webp" alt="Choosing a player in Atomic. The frame takes the color of each player."> |

</details>

<details>
<summary>More of Friday Night</summary>

| | |
| --- | --- |
| <img src="docs/images/friday-files.webp" alt="A list of games in Friday Night, with Mario Kart 64 selected."> | <img src="docs/images/friday-covers.webp" alt="A grid of covers in Friday Night, with StarCraft 64 selected."> |
| <img src="docs/images/friday-page.webp" alt="The page of Mischief Makers in Friday Night."> | <img src="docs/images/friday-cheats.webp" alt="The cheats of GoldenEye 007 in Friday Night."> |
| <img src="docs/images/friday-start.webp" alt="The Start menu over a list of games in Friday Night."> | <img src="docs/images/friday-playtime.webp" alt="Games sorted by playtime in Friday Night, with the hours behind each name."> |

</details>

<details>
<summary>More of Poster</summary>

| | |
| --- | --- |
| <img src="docs/images/poster-files.webp" alt="A list of games in Poster, with Mario Kart 64 selected."> | <img src="docs/images/poster-covers.webp" alt="A grid of covers in Poster, with StarCraft 64 selected."> |
| <img src="docs/images/poster-page.webp" alt="The page of Mischief Makers in Poster."> | <img src="docs/images/poster-cheats.webp" alt="The cheats of GoldenEye 007 in Poster."> |
| <img src="docs/images/poster-start.webp" alt="The Start menu over a list of games in Poster."> | <img src="docs/images/poster-playtime.webp" alt="Games sorted by playtime in Poster, with the hours behind each name."> |

</details>

<details>
<summary>More of Classic</summary>

| | |
| --- | --- |
| <img src="docs/images/classic-files.webp" alt="A list of games in Classic, with Mario Kart 64 selected."> | <img src="docs/images/classic-covers.webp" alt="A grid of covers in Classic, with StarCraft 64 selected."> |
| <img src="docs/images/classic-page.webp" alt="The page of Mischief Makers in Classic."> | <img src="docs/images/classic-cheats.webp" alt="The cheats of GoldenEye 007 in Classic."> |
| <img src="docs/images/classic-start.webp" alt="The Start menu over a list of games in Classic."> | <img src="docs/images/classic-playtime.webp" alt="Games sorted by playtime in Classic, with the hours behind each name."> |

</details>

Classic has 13 color themes and background pictures.

| Classic | Changing the color theme |
| --- | --- |
| <img src="docs/images/classic.webp" alt="Classic: the selection moves down a list of games, on to Discover, and through its rows of covers."> | <img src="docs/images/themes.webp" alt="The settings. The colors of the menu change while the cursor moves through the names of the themes."> |

<p align="center"><img src="docs/images/all-themes.webp" width="640" alt="The same list of games in all 13 color themes, each with its name."></p>

Your own music plays while you browse, and four **visualizers** move with it. [About music](docs/41_music.md)

| Bars | Pulse Wash | Sunburst |
| --- | --- | --- |
| <img src="docs/images/visualizer-bars.webp" alt="Bars: columns behind the menu rise and fall with the music."> | <img src="docs/images/visualizer-pulse.webp" alt="Pulse Wash: the background glows with the beat."> | <img src="docs/images/visualizer-sunburst.webp" alt="Sunburst: rays behind the menu grow with the music."> |

| Oscilloscope | The music player |
| --- | --- |
| <img src="docs/images/visualizer-oscilloscope.webp" alt="Oscilloscope: the wave of the music runs across the background."> | <img src="docs/images/music.webp" alt="The music player with a waveform and the position in the song."> |

Leave it alone and a **screensaver** starts. There are five. Attract Mode shows boxes from your library, and now and then asks you which game it is. `A` opens the game.

| Attract Mode | Attract Mode asks |
| --- | --- |
| <img src="docs/images/attract.webp" alt="Attract Mode: the box of a game arrives and turns around, with a line about the game below it."> | <img src="docs/images/quiz.webp" alt="Attract Mode asks which game a clue is about. The box turns around and shows its cover."> |

| 3D Pipes | Living Gradient |
| --- | --- |
| <img src="docs/images/pipes.webp" alt="3D Pipes: colored pipes grow through a dark room."> | <img src="docs/images/gradient.webp" alt="Living Gradient: soft patches of blue, purple and pink drift into each other."> |

| Mystify | DVD Logo |
| --- | --- |
| <img src="docs/images/mystify.webp" alt="Mystify: two shapes of thin lines bounce around and leave trails."> | <img src="docs/images/dvd.webp" alt="DVD Logo: the logo flies into a corner of the screen and changes its color."> |

[All clips, large](docs/24_clips.md)

## Everything it does

**Find a game**
- [Discover](docs/31_file_browser.md#discover): the last games you played, four for tonight, games you never started, games that came out in this month, and favorites you forgot
- [Search](docs/31_file_browser.md#search) in the whole card while you type
- [Lists with clean names](docs/31_file_browser.md#lists), sorted from A to Z, Z to A, or as they are on the card, and a [grid of covers](docs/31_file_browser.md#covers)
- [History, favorites and playtime](docs/31_file_browser.md#history-and-playtime), which stay with a game when you move its file. How long you played in each month is recorded too, but no screen shows it yet.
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
- [NES, SNES, Game Boy, Game Boy Color, Master System, Game Gear, Channel F and Genesis](docs/18_emulators.md) games in emulators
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
- [Music](docs/41_music.md) from MP3 and WAV64 files, for the menu or for one playlist, and a [music player](docs/41_music.md#listen-to-music)
- Four [visualizers](docs/41_music.md#visualizers): Bars, Pulse Wash, Sunburst and Oscilloscope, in three strengths
- [Sound effects](docs/32_menu_settings.md#sound), with their own set in Friday Night
- [Your own font](docs/81_faq.md#the-menu-says-that-my-font-cant-be-used), if you make one

**Look after the card**
- [A setup tool](docs/10_getting_started_sd.md#the-setup-tool) for Windows, macOS and Linux that never changes your games, saves or settings
- [An update](docs/80_update_the_menu.md) replaces one file
- Open ZIP files and take files out of them, look at pictures and texts, and show [hidden files](docs/32_menu_settings.md#games-and-files)
- [A safe start](docs/11_menu_controls.md#safe-start) with `Z`, if a picture or a song stops the menu
- See the header and the check code of a ROM, and pages about the menu, the flashcart and the console
- [Set the clock](docs/32_menu_settings.md#console) of the flashcart

Something doesn't work? [Questions and problems](docs/81_faq.md) · Want to build the menu? [Developer guide](docs/99_developer_guide.md) · [What this menu is made of](docs/90_projects_used.md)

## Fast, and tested on a real N64

A frame takes 16.7 ms at 60 frames a second, and the menu tries to have each one ready in that time. Music goes on without gaps, also on a slow card. When the power goes or the card is full while a file is written, the old version stays. A new save on an exFAT card is [the exception](docs/23_saves.md#older-saves), so FAT32 is safer. Cheats, 64DD disks, every look but Classic, the 3D views, and the screensavers 3D Pipes and Attract Mode need an Expansion Pak.

The menu only draws what changed. It reads the card in small pieces between two frames, and music comes first.

Every version runs on a real N64 with a SummerCart64 and in an emulator before it comes out, with random button presses on thousands of screens and with a card that is far too slow. Tests on a PC cut the power at each write while an older save is kept or put back, and at the riskiest step of saving settings and playtime. A special build draws every frame twice, once only the changes and once everything, and compares them.

| On a real N64, version of December 27, 2026 | Classic | Friday Night | Atomic | Poster |
| --- | --- | --- | --- | --- |
| A list, at rest | 59.9 (0) | 59.9 (1) | 60.0 (1) | 60.0 (0) |
| A list, holding down | 60.0 (0) | 60.0 (0) | 59.9 (0) | 59.6 (3) |
| Going through Discover | 60.0 (2) | 59.6 (1) | 58.9 (6) | 58.0 (12) |

The numbers are frames a second, and in brackets how many frames came late, out of 150 to 200. When you change tabs, the whole screen is new, and more frames come late in every look but Classic. [How it is measured](docs/99_developer_guide.md#speed)

## Get started

You need a SummerCart64, an SD card, and your own games. An Expansion Pak is worth having, but the menu runs without one.

1. Download [n64-menu-complete.zip](https://github.com/kenbam/n64-menu-extras/releases/latest/download/n64-menu-complete.zip) and unpack it. It has the menu, box art, texts and emulators, 780 MB in all. The [small download](../../releases/latest) is the same without box art, 3 MB.
2. Copy everything in it to the top of your SD card.
3. Copy your games to the card, in any folders you like except `menu`. Put the card in the SummerCart64 and turn on the N64.

**Do you have a menu on the card already?** Then copy only `sc64menu.n64`, and coming from version 1.0.0 also `games.idx` into the folder `menu`. On a Mac, copying the folder `menu` over the old one deletes your settings, playtime and older saves. [How to update](docs/80_update_the_menu.md)

192 scanned [manuals](docs/21_game_manuals.md#get-the-manuals) are a download of their own. [Setting up a card](docs/10_getting_started_sd.md) has more help.

The menu comes without games and without the startup programs of the 64DD. The box art and the manuals are in [their own project](https://github.com/kenbam/n64-menu-extras).

## What to know before

- **Cheats** are made for one version of a game. The wrong code can crash it.
- **The pictures here** come from an emulator, frame by frame, with a made-up history.

## Thank you

[Mateusz Faderewski (Polprzewodnikowy)](https://github.com/Polprzewodnikowy) made the [SummerCart64](https://github.com/Polprzewodnikowy/SummerCart64) and started [N64FlashcartMenu](https://github.com/n64brew/N64FlashcartMenu), the menu that this one is based on. [Robin Jones (NetworkFusion)](https://github.com/networkfusion) built much of that menu. You can support both on Ko-fi: [Mateusz](https://ko-fi.com/polprzewodnikowy), [Robin](https://ko-fi.com/networkfusion).

These people worked on N64FlashcartMenu too, and some of it is still in here: [Suprapote](https://github.com/Suprapote), [Christopher Bonhage](https://github.com/meeq), [Víctor "IlDucci"](https://github.com/IlDucci), [Ross Gouldthorpe](https://github.com/thegouldfish), [VicesOfTheMind](https://github.com/VicesOfTheMind), [thekovic](https://github.com/thekovic), [dpranker](https://github.com/dpranker), [LuEnCam](https://github.com/LuEnCam), [XLuma](https://github.com/XLuma), [Fazana](https://github.com/FazanaJ), [Giovanni Bajo](https://github.com/rasky), [Guillermo Horacio Romero Villa](https://github.com/E1ite007), [kaylagator](https://github.com/kaylagator), [floppyD](https://github.com/floppyD), [Andrew C. Dvorak](https://github.com/acdvorak), [Jose Diaz-Gonzalez](https://github.com/josegonzalez) and [john-steinmeyer](https://github.com/john-steinmeyer). Thanks to [everybody else who helped N64FlashcartMenu](https://github.com/n64brew/N64FlashcartMenu/graphs/contributors), and to the people who build their own menus from it, such as [SummerStation64](https://github.com/Kerillian0/SummerStation64), [N64ever](https://github.com/bjerreman/N64FlashcartMenu-N64ever) and [TheLeggett's](https://github.com/TheLeggett/N64FlashcartMenu).

And to those whose work this menu runs on or learns from:

- The emulators: [Atomic64 NES](https://github.com/kenbam/Atomic64NES), based on [Neon64 2.0](https://github.com/hcs64/neon64v2) by Adam Gashlin. [sodium64](https://github.com/Hydr8gon/sodium64) for the SNES by Hydr8gon ([Patreon](https://www.patreon.com/Hydr8gon), [PayPal](https://paypal.me/Hydr8gon)), [continued](https://github.com/ironangelo/sodium64) by ironangelo. [smsPlus64](https://github.com/fhoedemakers/smsplus64) for Sega systems by Frank Hoedemakers. [Press-F-Ultra](https://github.com/celerizer/Press-F-Ultra) for the Channel F by Keith Bourdon. [gb64](https://github.com/lambertjamesd/gb64) for the Game Boy by lambertjamesd, which the menu can start but doesn't come with.
- The [Reality Development Kit](https://github.com/n64brew/realitydevkit), the successor of [libdragon](https://github.com/DragonMinded/libdragon), which makes writing for the N64 a pleasure, and the [N64brew Wiki](https://n64brew.dev), which explains the rest.
- [ares](https://github.com/ares-emulator/ares) for the list of what each game saves to, and [gopher64](https://github.com/gopher64/gopher64), in which every screen is tested.
- Box art: [n64-flashcart-menu-metadata](https://github.com/n64-tools/n64-flashcart-menu-metadata) and [libretro-thumbnails](https://github.com/libretro-thumbnails/Nintendo_-_Nintendo_64).
- Facts about the games: Wikipedia, [libretro-database](https://github.com/libretro/libretro-database), [OpenVGDB](https://github.com/OpenVGDB/OpenVGDB), [TheGamesDB](https://thegamesdb.net), GameFAQs and MobyGames. The texts were written for this menu with the help of AI.
- Cheats: [Project64](https://github.com/project64/project64) and everybody who found the codes in its files.
- Manuals: the people who scanned [these 205](https://archive.org/details/Nintendo64Manuals_201812).

This is a separate project with its own direction. Please bring questions about it here and not to them.

## License

The menu is under the [GNU Affero General Public License](LICENSE.md). It is a personal project and doesn't take contributions, but you are welcome to use, change and share it.

Libraries, fonts, sounds and data have their own licenses: [Projects and data this menu uses](docs/90_projects_used.md).

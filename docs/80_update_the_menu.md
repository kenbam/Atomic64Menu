[Back to the index](./00_index.md)
# Update the menu

1. Download `sc64menu.n64` from the [latest release](../../../releases/latest).
2. Copy it to the top of the SD card, over the old one.
3. If your version is 1.0.0, also download `games.idx` there, and copy it into the folder `menu` on the card.
4. Without an Expansion Pak and with more than about 1,000 games on the card, delete `menu/library.idx` if Discover says that the list is too large. The menu makes a shorter one. Favorites, playtime and playlists stay.

**Copy only these files.** Never copy the folder `menu` from a download over the one on your card. A Mac deletes the old folder first, and your settings, playtime, history, favorites and older saves are in it.

**Finish suspended games first.** A [suspended game](./25_menu_in_the_game.md#suspend-a-game) may only go on with the menu that suspended it. Your saves stay.

## New texts, emulators or box art
The release notes say when one of these files is new. Unpack the download on your computer, open its folder `menu`, and copy the file into the folder `menu` on the card, one at a time:

| File | What it is |
| --- | --- |
| `games.idx` | What the menu knows about all games, for the lists and Discover |
| `texts.pack` | The descriptions of the games |
| The files in `emulators` | Into the folder `emulators` on the card |
| `boxes.pack`, `boxes-large.pack` | The boxes in 3D |
| `labels-large.pack` | The labels of the cartridges, to read them |

If you started without box art, get [n64-menu-art.zip](https://github.com/kenbam/n64-menu-extras/releases/latest/download/n64-menu-art.zip). Copy everything in it into the folder `menu` on the card. If you put pictures of your own in `menu/metadata`, keep a copy of them first.

## The firmware
The firmware of the SummerCart64 is something else. It is updated [over USB](https://github.com/Polprzewodnikowy/SummerCart64/blob/main/docs/00_quick_startup_guide.md#firmware-backupupdate).

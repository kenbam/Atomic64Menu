[Back to the index](./00_index.md)
# Manuals

The menu shows the scanned manual of a game, and the music keeps playing while you read. The manuals are a [download of their own](#get-the-manuals).

### Reading
A game with a manual has `L: Manual` at the bottom of its page. In a look with buttons there is also a button "Manual". In a list, press `R` and choose "Read the manual".

First you see the whole page, or both pages if the scan has two next to each other.

| Button | Whole page | Reading |
| --- | --- | --- |
| `A` | Read this page | Read on: down the page, then the next page |
| Left, right | Turn the page | Turn the page |
| C up, C down | 5 pages back or forward | Move faster |
| Stick up, down | | Move |
| `R` | Read this page | Larger |
| `L` | | Smaller |
| `Start` | Show or hide the help | Show or hide the help |
| `B` | Close | Whole page |

With the larger size the stick moves in all directions, and C left and right turn the page.

The menu opens a manual where you closed it the last time.

### Get the manuals
Download [n64-menu-manuals.zip](https://github.com/kenbam/n64-menu-extras/releases/latest/download/n64-menu-manuals.zip) (2 GB) and unpack it on your computer. Copy the folder `manuals` into the folder `menu` on the card. It has 192 manuals, made from a [public set](https://archive.org/details/Nintendo64Manuals_201812) of American ones. The menu finds the right one for each game by itself. If you only want a few, copy only those files into `menu/manuals`.

### With the setup tool
The [setup tool](./10_getting_started_sd.md#the-setup-tool) can make manuals from your own PDFs, CBZ files or folders of pictures. Your computer needs two free programs to read them:

| | |
| --- | --- |
| Windows | `winget install ImageMagick.ImageMagick oschwartz10612.Poppler` |
| macOS | `brew install imagemagick poppler` |
| Linux | `sudo apt install imagemagick poppler-utils` |

Open a new terminal afterwards:

    python tools/setup_card.py D: --manuals "C:/Scans"

With `--manuals yes` it makes them from the public set, only for the games on your card. A manual takes about 20 seconds to make, and 5 to 20 MB on the card. Games that have one already are left out, so you can stop and start again.

### Making them yourself
`tools/manuals/make_manuals.py` makes them from PDFs, CBZ or ZIP files with pictures, and folders of pictures. It needs Python 3, [ImageMagick](https://imagemagick.org), and for PDFs `pdftoppm` from Poppler. Put the SD card into the PC and name the card and your scans:

    python tools/manuals/make_manuals.py D:/ "C:/Scans"

Each scan goes to the game with the same name. `Super Mario 64 (USA).pdf` is for Super Mario 64, wherever its file is on the card. If there are two for a game, it takes the one from the same region. If a name is only similar, the tool asks, or lists it at the end and makes nothing. Then name the game yourself:

    python tools/manuals/make_manuals.py D:/ scan.pdf --game "Super Mario 64"

- `--list` only shows which scan goes to which game.
- `--single` is for wide scans that are one page. Otherwise a wide scan is cut in two for reading.
- `--again` makes manuals again that are already there.

With `--game` you can name several scans. They become one manual, in this order. Use it for a reference card:

    python tools/manuals/make_manuals.py D:/ "Mario Kart 64.pdf" "Mario Kart 64 - Reference Card.pdf" --game "Mario Kart 64"

Scans about the console, a Controller Pak, Expansion Pak, Transfer Pak, Tremor Pak or GameShark belong to no game. The tool lists them and leaves them out.

A page of a scan takes about 0.65 MB, so most manuals take 5 to 20 MB. The tool also writes the playlist `Playlists/Games with a manual.m3u`. If you change that list, delete the line `# Made by make_manuals.py` from it, and the tool leaves it alone. It never changes your scans.

### Where they are
All manuals are in `menu/manuals`, one file for each game. To remove a manual, delete its file. You can rename a file, but keep one of these endings, because the menu finds the manual by it:

- `Super Mario 64 (NSME).manual`: the game code in brackets. This works for each copy of the game. A game without a manual for its own region gets the one from another region.
- `My Homebrew.manual`: the name of the game's file. Homebrew and hacks need this, because they often share a game code.

### Older manuals
Manuals that are folders like `menu/metadata/N/S/M/E/manual` still work with an Expansion Pak, but each page takes about a second to load. The tool turns them into the new kind, which loads at once. If you still have the scans, make the manual from those, because the pages get sharper.

    python tools/manuals/make_manuals.py D:/ D:/menu/metadata

It leaves the old folders where they are. If a game has both, the menu shows the new one.

### When something is wrong
- **"This manual can't be read."** The file is damaged or was not copied completely. Copy it again.
- **"This page can't be read."** The card had an error at this page. Press `A` to try again. The other pages still work.
- **"This manual needs the Expansion Pak."** The manual is one of the older folders. Turn it into the new kind.
- **"There is not enough memory for this manual."** With many games on the card, the console needs an Expansion Pak for manuals. If the memory is just enough, the manual opens, but its pages can't be made larger.

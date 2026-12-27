[Back to the index](./00_index.md)
# Set up an SD card

You need a SummerCart64, an SD card, a computer with a card reader, and your own N64 ROMs. An Expansion Pak is worth having, because [some features need it](./81_faq.md#do-i-need-an-expansion-pak). Setting up takes a few minutes, and copying the games takes as long as your card needs.

At the end the menu has box art, descriptions, playlists, and a Discover tab that suggests what to play. Saves work without any setup.

## 1. Check the card
Most SD cards are ready as they are. The SummerCart64 reads FAT32 and exFAT. If your card has another format, copy what you need off it and format it as exFAT.

The [quick start guide](https://github.com/Polprzewodnikowy/SummerCart64/blob/main/docs/00_quick_startup_guide.md) of the SummerCart64 says how to update its firmware. You can do that later.

## 2. Copy your games to the card
Any folders and any file names are fine, and so are `.z64`, `.n64` and `.v64` files. Unpack `.zip` files first. Keep your games out of the folder `menu`, which belongs to the menu.

Nobody can give you the games. This project has none, and no links to any.

## 3. Get the package
Download `n64-menu.zip` from the [latest release](../../../releases/latest) and unpack it anywhere on the computer. It has the menu, the setup tool, the texts for the games, and some playlists.

## 4. Run the setup tool
The tool needs [Python](https://www.python.org/downloads/) 3.8 or newer, and nothing else.

Open a terminal in the unpacked folder `N64 menu`. On Windows, right-click in the folder and choose **Open in Terminal**. Then run the line for your computer, with the drive of your card:

| | |
| --- | --- |
| Windows | `python setup_card.py D:` |
| macOS | `python3 setup_card.py /Volumes/N64` |
| Linux | `python3 setup_card.py /media/you/N64` |

It asks up to four questions:

- **Box art, about 42 MB. Download it?** This is a download of its own, and nothing else needs it. Without it, games show a plain picture. `SOURCES.csv` in it says where each picture comes from. The pictures belong to the publishers of the games.
- **Large pictures of the boxes for the 3D view, about 170 MB?** With these you can pick up a box and turn it around.
- **The fronts and backs so large that you can read them on a TV, about 400 MB?** Only with the ones above. Copying them takes some minutes more.
- **Add some playlists?** See [Playlists](./20_playlists.md) for what they are.

If you say no, you can still change your mind: add `--pictures yes`, `--boxes yes`, `--box-scans yes` or `--label-scans yes` the next time.

If a download fails, the rest is set up all the same. Run the tool again to try once more.

Then it copies the menu, the texts and the pictures, and makes the list that Discover needs. For 360 games this takes about half a minute on a fast disk, and longer on a slow card. At the end it names what is missing, such as a game it does not know.

Your games, saves, settings and playlists are never changed. To see what the tool would do, add `--dry-run`. Then it writes nothing and downloads nothing.

## 5. Play
Eject the card, put it in the SummerCart64, and turn the console on.

![The first screen with a few games](images/setup-files.webp)

`C-Left` and `C-Right` change the tab. `A` opens a game, and `A` again starts it. `Start` opens the search and the settings. Here are [all buttons](./11_menu_controls.md).

Set the clock once, with `Start` and **Settings**, so that the history and your saves have the right dates.

## When you add games later
Copy them to the card and run the tool again. It only adds what is new, so this takes a few seconds. It leaves alone what you changed: a text you wrote, a picture you replaced, or a playlist you deleted.

## Without Python
Copy everything in the folder `Without Python` to the card. You get the menu, the texts for all games, and the playlists that fill themselves. Box art, Discover and the search over the whole card need the tool.

## More
- **Manuals:** the menu can show the manual of a game, and the tool can make the manuals for you. Your computer needs two more programs for that. See [Manuals](./21_game_manuals.md).
- **Your own box art:** `--pictures FOLDER` takes PNG files from a folder on your computer. They can have the names of your ROMs. See [Box art and texts](./19_gamepak_boxart.md).
- **Your own texts:** put a text file in `menu/my-texts/NKTE`, where `NKTE` is the game code. It replaces the text of the package, and an empty file removes it. For a hack, use its check code as the name of the folder. The names are `hook.txt`, `description.txt`, `notable.txt`, `trivia.txt`, `reception.txt`, `warnings.txt` and `metadata.ini`. `hook.txt` is the line "In short" on the page of a game, and `short-desc` in `metadata.ini` is the line in Discover. Nothing but you writes to that folder.
- **Many text files from an older setup:** files in `menu/metadata` win over the package. To make the package win and keep the files, run `python library/text_pack.py -o D:/menu/texts.pack --first`. To pack the files themselves, run `python library/text_pack.py D:/menu/metadata -o D:/menu/texts.pack`. The setup tool leaves such a pack alone. Delete it to get the texts of the package back.
- **Cheats:** download the folder `Config/Cheats` of [Project64](https://github.com/project64/project64/tree/1bde8589e95478a7e82bfa67e84c3face0802e1b/Config/Cheats) and add `--cheats FOLDER`. You get the cheats that were made for your version of each game. Not all of them were tried. Games that already have a cheat file keep it. Cheats need an Expansion Pak, see [Cheats](./13_datel_cheats.md).
- **Prepare a folder first:** `--folder` sets up a folder on your computer that you copy to a card later.
- **Games of other consoles** need an emulator on the card. The tool offers them when it finds such games. The one for Game Boy and Game Boy Color you add yourself, see [which one](./18_emulators.md).
- **64DD disks** need the IPL file of the drive, see [64DD](./17_64dd.md).
- **Saves:** where they are and how to bring your old ones, see [Saves](./23_saves.md).

## If something is wrong
| What you see | What to do |
| --- | --- |
| "The card is formatted as NTFS" | Format it as exFAT. This deletes what is on it. |
| "The card is write protected" | Move the small switch on the side of the card or its adapter. |
| "No description for these" | The game works. The tool does not know it, which is normal for homebrew. |
| `python` is not found, or opens a store | Install Python from the link above. On Windows, tick **Add python.exe to PATH** in its installer, and open a new terminal. |
| Discover asks for a list of your games | Run the tool again with the card in the computer. |
| `CERTIFICATE_VERIFY_FAILED` on a Mac | Open the folder of your Python version in **Applications** and double-click **Install Certificates.command**. The installer from python.org needs this once. |
| "These can't be read" | The card or the file is damaged. Copy the game to the card again. If more files are damaged, use another card. |
| A playlist or picture is damaged | Delete it and run the tool again, for playlists with `--playlists yes`. The menu, the texts and the lists are checked and made new by themselves. |
| The large pictures of the boxes are damaged | Delete `menu/boxes.pack` and run the tool again with `--boxes yes`. For `menu/boxes-large.pack` it is `--box-scans yes`, and for `menu/labels-large.pack` it is `--label-scans yes`. |
| "The menu on the card is newer", or "from somewhere else" | It stays. To replace it with the one of the package, add `--menu sc64menu.n64`. |
| A file with `-before` in its name | A copy of a menu, list or cover file that was not from the tool. Delete it if you don't miss anything. |
| The tool was stopped, or the card was pulled out | Run it again. It goes on where it was. |
| The console shows no menu | `sc64menu.n64` must be at the top of the card and not in a folder. |

## What is on the card afterwards
```plaintext
SD:\
├── sc64menu.n64            the menu
├── (your folders)\
│   ├── a game.z64
│   └── saves\              made by the menu, next to your games
├── Playlists\
└── menu\
    ├── texts.pack          the texts for all games
    ├── metadata\           box art
    ├── my-texts\           your own texts
    ├── library.idx         the list for Discover and the search
    ├── covers.pack         small covers for the grid
    ├── emulators\          from the tool, or yours
    └── 64ddipl\            you add these
```

## Make the package yourself
1. [Build the menu](./99_developer_guide.md#build). The result is `output/sc64menu.n64`.
2. Run `python tools/setup/make_zip.py`. The result is `output/n64-menu.zip`.

You can also skip the package and run `python tools/setup_card.py D:` right in the source folder.

## Another flashcart?
This menu only works with the SummerCart64. For others, look at the [original project](https://github.com/n64brew/N64FlashcartMenu).

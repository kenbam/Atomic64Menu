[Back to the index](./00_index.md)
# Set up an SD card

You need a SummerCart64, an SD card, a computer with a card reader, and your own N64 ROMs. An Expansion Pak is worth having, because [some features need it](./81_faq.md#do-i-need-an-expansion-pak). Setting up takes a few minutes, and copying the games takes as long as your card needs.

At the end the menu has box art, descriptions, 3D boxes and emulators for older consoles. Saves work without any setup.

**Do you have a menu on the card already?** Then see [Update the menu](./80_update_the_menu.md), and don't copy the folder `menu` over the old one.

## 1. Check the card
Most SD cards are ready as they are. The SummerCart64 reads FAT32 and exFAT. If your card has another format, copy what you need off it and format it as exFAT.

The [quick start guide](https://github.com/Polprzewodnikowy/SummerCart64/blob/main/docs/00_quick_startup_guide.md) of the SummerCart64 says how to update its firmware. You can do that later.

## 2. Copy the menu to the card
Download [n64-menu-complete.zip](https://github.com/kenbam/n64-menu-extras/releases/latest/download/n64-menu-complete.zip) (780 MB) and unpack it on your computer. On Windows, right-click it and choose **Extract All**. Then copy everything in the unpacked folder to the top of the card. The file `sc64menu.n64` must be at the top and not in a folder.

If you don't want box art, take `n64-menu.zip` from the [latest release](../../../releases/latest). It is 3 MB and has everything else.

## 3. Copy your games to the card
Any folders and any file names are fine, and so are `.z64`, `.n64` and `.v64` files. Unpack `.zip` files first. Keep your games out of the folder `menu`, which belongs to the menu. Games for [NES, SNES, Master System and Game Gear](./18_emulators.md) can go on the card too.

Nobody can give you the games. This project has none, and no links to any.

To read the manuals on the TV, [add them](./21_game_manuals.md#get-the-manuals) now or later.

## 4. Play
Eject the card, put it in the SummerCart64, and turn the console on.

![The first screen with a few games](images/setup-files.webp)

`C-Left` and `C-Right` change the tab. `A` opens a game, and `A` again starts it. `Start` opens the search and the settings. Here are [all buttons](./11_menu_controls.md).

Set the clock once, with `Start` and **Settings**, so that the history and your saves have the right dates.

The menu looks at your games while you use it, and Discover fills up. When you add games later, copy them to the card. The menu finds them by itself, and their box art and texts are there already.

## The setup tool
You don't need it. It makes `covers.pack`, which makes the grid of covers faster, and lets your own playlists and texts count in Discover. It needs [Python](https://www.python.org/downloads/) 3.8 or newer, and nothing else.

Download the [source](https://github.com/kenbam/Atomic64Menu/archive/refs/heads/main.zip) and unpack it. Open a terminal in that folder and run the line for your computer, with the drive of your card:

| | |
| --- | --- |
| Windows | `python tools/setup_card.py D:` |
| macOS | `python3 tools/setup_card.py /Volumes/N64` |
| Linux | `python3 tools/setup_card.py /media/you/N64` |

It asks before it downloads something. If your card has the box art from the zip, say no to the pictures.

Your games, saves, settings and playlists are never changed. To see what the tool would do, add `--dry-run`. Then it writes nothing and downloads nothing. Run it again after you add games. It only adds what is new, and leaves alone what you changed.

## More
- **Your own box art:** `--pictures FOLDER` of the setup tool takes PNG files from a folder on your computer. They can have the names of your ROMs. For a game that has a picture from the download, delete the `.nimg` file of that picture first. See [Box art and texts](./19_gamepak_boxart.md).
- **Your own texts:** put a text file in `menu/my-texts/NKTE`, where `NKTE` is the game code. It replaces the text of the package, and an empty file removes it. For a hack, use its check code as the name of the folder. The names are `hook.txt`, `description.txt`, `notable.txt`, `trivia.txt`, `reception.txt`, `warnings.txt` and `metadata.ini`. `hook.txt` is the line "In short" on the page of a game, and `short-desc` in `metadata.ini` is the line in Discover. Nothing but you writes to that folder.
- **Many text files from an older setup:** files in `menu/metadata` win over the package. To make the package win and keep the files, run `python tools/library/text_pack.py -o D:/menu/texts.pack --first`. To pack the files themselves, run `python tools/library/text_pack.py D:/menu/metadata -o D:/menu/texts.pack`. The setup tool leaves such a pack alone. Delete it to get the texts of the package back.
- **Cheats:** download the folder `Config/Cheats` of [Project64](https://github.com/project64/project64/tree/1bde8589e95478a7e82bfa67e84c3face0802e1b/Config/Cheats) and add `--cheats FOLDER` to the line of the setup tool. You get the cheats that were made for your version of each game. Not all of them were tried. Games that already have a cheat file keep it. Cheats need an Expansion Pak, see [Cheats](./13_datel_cheats.md).
- **Prepare a folder first:** `--folder` sets up a folder on your computer that you copy to a card later.
- **Games of other consoles** run in the emulators from the download. The one for Game Boy and Game Boy Color you add yourself, see [which one](./18_emulators.md).
- **64DD disks** need the IPL file of the drive, see [64DD](./17_64dd.md).
- **Saves:** where they are and how to bring your old ones, see [Saves](./23_saves.md).

## If something is wrong
| What you see | What to do |
| --- | --- |
| "The card is formatted as NTFS" | Format it as exFAT. This deletes what is on it. |
| "The card is write protected" | Move the small switch on the side of the card or its adapter. |
| "No description for these" | The game works. The tool does not know it, which is normal for homebrew. |
| `python` is not found, or opens a store | Install Python from the link above. On Windows, tick **Add python.exe to PATH** in its installer, and open a new terminal. |
| Games have the names of their files, and Discover says little about them | `menu/games.idx` is missing. Download `games.idx` from the [latest release](../../../releases/latest) and copy it into the folder `menu` on the card. |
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
    ├── boxes.pack          the boxes in 3D
    ├── boxes-large.pack    the boxes so large that you can read them
    ├── metadata\           box art
    ├── my-texts\           your own texts
    ├── games.idx           what the menu knows about all games
    ├── library.idx         made by the menu: the list of your games
    ├── covers.pack         from the tool: small covers for the grid
    ├── emulators\          for games of other consoles
    ├── manuals\            if you add them
    ├── about\              licenses, and where the pictures come from
    └── 64ddipl\            you add these
```

## Make the downloads yourself
[Build the menu](./99_developer_guide.md#build) first. The [developer guide](./99_developer_guide.md#a-release) says how to pack them.

## Another flashcart?
This menu only works with the SummerCart64. For others, look at the [original project](https://github.com/n64brew/N64FlashcartMenu).

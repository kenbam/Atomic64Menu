[Back to the index](./00_index.md)
# Box art and texts

Pictures and texts are in `/menu/metadata` on the SD card, one folder for each game. How to get them is on the page about
[setting up a card](./10_getting_started_sd.md). This page is for changing them or adding your own.

## Where the folder of a game is
The path is the game code, one letter for each folder. The page **ROM information** of a game shows its code: open the game, press `R`, choose **Advanced**.

| Game | Folder |
| --- | --- |
| GoldenEye, American (NGEE) | `/menu/metadata/N/G/E/E/` |
| GoldenEye, European (NGEP) | `/menu/metadata/N/G/E/P/` |
| GoldenEye, any region | `/menu/metadata/N/G/E/` |
| Homebrew with a game code like `xEDx` | `/menu/metadata/homebrew/<game title>/` |

A hack often has the code of the game it was made from. Give it a folder with its check code instead, which the menu looks for first:
`/menu/metadata/rom/D68CEFC00B81D955/`. The check code is in the ROM information too.

## Pictures
All pictures are PNG files. Only the front is needed.

| File | Size |
| --- | --- |
| `boxart_front.png`, `boxart_back.png` | 158x112. Japanese boxes 112x158, 64DD boxes 129x112 |
| `boxart_top.png`, `boxart_bottom.png` | 158x22 |
| `boxart_left.png`, `boxart_right.png` | 112x22 |
| `gamepak_front.png`, `gamepak_back.png` | 158x112 or 158x158, with the cartridge as wide as the picture and in the middle |

Left and right on the page of a game go through the pictures that are there. The 3D box and cartridge use them as well.

A picture can also be a `.nimg` file, such as `boxart_front.png.nimg`. It loads faster, and the menu takes it first. The PNG doesn't have to be there then.

## Texts
`metadata.ini` in the folder of a game says what the lists, the search for similar games and smart playlists know about it:

```ini
[meta]
name=Mario Kart 64
author=Nintendo
developer=Nintendo EAD
genre=Racing
series=Mario Kart
players=1-4
modes=Grand Prix, Versus, Battle
release-year=1996
esrb=E
short-desc=Arcade kart racer with battle arenas and four-player split-screen.
```

`author` is the publisher. `esrb` is E, E10+, T, M or AO. Longer texts are files of their own next to it: `description.txt`, `why_play.txt`, `trivia.txt`,
`reception.txt` and some more. **About this game** shows them.

After changing pictures or texts, run `tools/covers/make_cover_pack.py` and `tools/library/make_library_index.py` again, so that the grid and Discover know about it.

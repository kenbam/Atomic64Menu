[Back to the index](./00_index.md)
# Box art and texts

[The download](./10_getting_started_sd.md) puts box art in `/menu/metadata` on the SD card, one folder for each game, and the texts for all games in
`/menu/texts.pack`. This page is for changing them or adding your own.

## Where the folder of a game is
The path is the game code, one letter for each folder. The page **ROM information** of a game shows its code: open the game, press `R`, choose **Advanced**.

| Game | Folder |
| --- | --- |
| GoldenEye, American (NGEE) | `/menu/metadata/N/G/E/E/` |
| GoldenEye, European (NGEP) | `/menu/metadata/N/G/E/P/` |
| GoldenEye, any region | `/menu/metadata/N/G/E/` |
| Homebrew with a game code like `xEDx` | `/menu/metadata/homebrew/<game title>/` |

A hack often has the code of the game it was made from. Give it a folder with its check code instead, which the menu looks for first:
`/menu/metadata/rom/D68CEFC00B81D955/`. The check code is in the ROM information too. Pictures that are not in this folder come from the one of the game.

## Pictures
All pictures are PNG files. Only the front is needed.

| File | Size |
| --- | --- |
| `boxart_front.png`, `boxart_back.png` | 158x112. Japanese boxes 112x158, 64DD boxes 129x112 |
| `boxart_top.png`, `boxart_bottom.png` | 158x22 |
| `boxart_left.png`, `boxart_right.png` | 112x22 |
| `gamepak_front.png`, `gamepak_back.png` | 158x112 or 158x158, with the cartridge as wide as the picture and in the middle |

Left and right on the page of a game go through the pictures that are there. The 3D box and cartridge use them as well.

A picture can also be a `.nimg` file, such as `boxart_front.png.nimg`. It loads faster, and the menu takes it first. The PNG doesn't have to be there then. The download has its pictures in this form. To use a PNG of your own instead, delete the `.nimg` file with the same name.

## Texts
Your own texts go in `/menu/my-texts/NKTE`, where `NKTE` is the game code, or in a folder with the check code for one exact ROM. They win over the ones that came with
the menu, file by file, and an empty file removes a text. The setup tool never writes there. Text files in `/menu/metadata` work too.

`metadata.ini` in one of these folders says what the lists, the search for similar games and smart playlists know about it:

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
`reception.txt` and some more. **About this game** shows them. `hook.txt` is the line "In short" there, and `short-desc` is the line in Discover.

`trivia.txt` has one fact per line. The mark at the start of a line says where it is shown:

- `- ` on the page, and under the back of the 3D box.
- `? ` the same, and as a clue in Attract Mode. A clue with a word of the title in it is not used.
- `+ ` only on the page, because it says too much for somebody who hasn't played the game yet.

If you use the setup tool, run it again after changing pictures or texts, so that the grid and Discover know about it.

### Backs and sides of many boxes in one file
`menu/boxes.pack` has the back, the top and the sides of many boxes. Copying one file takes minutes, and thousands of small ones take hours. It is in
`n64-menu-complete.zip`. `Z` on the page of a game shows the box in 3D with these large pictures. The page takes its smaller ones from there too, if the game
has none in `menu/metadata`. A side without a picture gets the color of the edge of the front, with the title on the spine.

To make the file from your own scans, put them in folders named as above (`N/G/E/E/boxart_back.png`). 680 pixels wide or more looks best:

`python tools/covers/make_box_pack.py scans -o D:/menu/boxes.pack`

- It needs only Python. Run it again with more scans to add games and pictures to the file.
- A game needs `boxart_back.png`, and the other sides are optional. With `boxart_front.png`, the 3D box has a sharper front too.
- If only the left or only the right side has a picture, the 3D box shows it on both. The bottom always shows the picture of the top.
- The front still needs its own picture in `menu/metadata`, or the menu does not look for the game in the file.
- A side that looks as if it had no picture can come from an interrupted copy. Copy the file again, and always eject the card before you pull it out.
- Text has to be readable without turning the picture. On a real Japanese box, the title starts at the top on the left side and at the bottom on the right side.

### Scans to read
`menu/boxes-large.pack` has the front and the back as large as they were scanned, up to 1024 pixels. `R` in the 3D view shows them. It works together with
`menu/boxes.pack`, and only the part on the screen is in memory. This makes it from the same folders:

`python tools/covers/make_large_box_pack.py scans -o D:/menu/boxes-large.pack`

- It needs ImageMagick, and makes the whole file each time.
- Pictures are never enlarged, so how close you can go depends on the scan. 680 pixels are enough to read the text on most boxes, and 1024 are better.
- A back below 576 pixels, or below 304 for a high box, is left out, and then the front too.

`menu/labels-large.pack` has the labels of cartridges in the same way. `R` in the 3D view shows them while you hold the cartridge:

`python tools/covers/make_large_box_pack.py --labels scans -o D:/menu/labels-large.pack`

- The scans are the whole front of a cartridge as `N/G/E/E/gamepak_front.png`, 1700 x 1154 pixels or another size with that shape, without space around it. The tool cuts out the label.
- The game also needs its small `gamepak_front.png` in `menu/metadata`, 158 pixels wide. Without it the cartridge has the picture of the box on its label, and `R` only shows it as large as the screen.

[Return to the index](./00_index.md)
## Game Art Images
To use N64 game art images, place your PNG files within the `sd:/menu/metadata/` folder.

> [!WARNING]
> Older menu versions may not show boxart anymore. Game boxart is now stored in `sd:/menu/metadata/`, rather than the previous `sd:/menu/boxart/` folder. Please update your folder name and structure/content to ensure compatibility.

> [!TIP]
> As a starting point, here is a link to the latest, menu metadata: [Metadata link](https://github.com/n64-tools/n64-flashcart-menu-metadata/releases), which requires regular and independent updates.

#### Supported file names
- `boxart_front.png` (DEFAULT)
- `boxart_back.png`
- `boxart_top.png`
- `boxart_bottom.png`
- `boxart_left.png`
- `boxart_right.png`
- `gamepak_front.png`
- `gamepak_back.png`

#### Supported image sizes
Files must be in `PNG` format and use the following dimensions:
* American/European N64 boxart sprites: 158x112
* Japanese N64 boxart sprites: 112x158
* 64DD boxart sprites: 129x112
* GamePak front and back sprites: 158x112 or 158x158, with the cartridge as wide as the image and in the middle
* Boxart top/bottom spines: 158x22
* Boxart left/right spines: 112x22

Images will be loaded by directories using each character (case-sensitive) of the full 4-character Game Code (as identified in the menu ROM information):  
i.e. for GoldenEye NTSC USA (NGEE), this would be `sd:/menu/metadata/N/G/E/E/boxart_front.png`.  
i.e. for GoldenEye PAL (NGEP), this would be `sd:/menu/metadata/N/G/E/P/boxart_front.png`.

To improve compatibility between regions (as a fallback), you may exclude the region ID (last matched directory) for GamePaks to match with 3-character IDs instead:  
i.e. for GoldenEye, this would be `sd:/menu/metadata/N/G/E/boxart_front.png`.

ROMs that use the ["Advanced Homebrew ROM Header"](https://n64brew.dev/wiki/ROM_Header) Game ID (`xEDx`) are matched using the "Game Title" (not the Game Code):
e.g. `sd:/menu/metadata/homebrew/{game title}/boxart_front.png`

A hack or conversion often has the Game Code of another game. Give it its own images and texts in a folder named after the check code in the ROM information, which the menu looks for first:
e.g. `sd:/menu/metadata/rom/D68CEFC00B81D955/boxart_front.png`

Optional native sidecars can live beside any of these art files:
- `boxart_front.png.nimg`
- `boxart_back.png.nimg`
- `boxart_top.png.nimg`
- `boxart_bottom.png.nimg`
- `boxart_left.png.nimg`
- `boxart_right.png.nimg`
- `gamepak_front.png.nimg`
- `gamepak_back.png.nimg`

When present, the menu uses the `.nimg` sidecar first and falls back to the PNG.

The `.png` file itself is not strictly required if the matching `.png.nimg` file exists. In other words, a native replacement such as `boxart_front.png.nimg` can be used on its own.

**Warning**: Excluding the region ID may show a box art of the wrong region.

#### All backs and sides in one file
`sd:/menu/boxes.pack` has the back, the top and the sides of many boxes in one file. Copying it takes minutes, thousands of small images take hours.

- Z on a game page shows the box in 3D. It takes the large pictures from this file.
- The game page takes its smaller pictures from there, if the game has none in `sd:/menu/metadata/`.
- Sides without a picture get the color of the edge of the front, with the title on the spine.

Make it on a PC, from a folder with PNGs named as above (`N/G/E/E/boxart_back.png`). 680 pixels wide or more looks best:

`python tools/covers/make_box_pack.py scans -o D:/menu/boxes.pack`

- It needs only Python. Run it again with more scans to add games and pictures to the file.
- A game needs `boxart_back.png`, the other sides are optional. With `boxart_front.png`, the 3D box has a sharper front too.
- The front still needs its own image in `sd:/menu/metadata/`, or the menu does not look for the game in the file.
- The menu checks every picture when it loads it. A side that looks as if it had no picture can come from an interrupted copy, so copy the file again. Always eject the card before you pull it.
- Text has to be readable without turning the image. On a real Japanese box, the title starts at the top on the left side and at the bottom on the right side.

#### Iterating through game art images
When added, extra images will be used if available in this order:
- `boxart_back.png`
- `boxart_top.png`
- `boxart_bottom.png`
- `boxart_left.png`
- `boxart_right.png`
- `gamepak_front.png`
- `gamepak_back.png`

On the ROM load screen, you can cycle through available images using the **D-pad left**/**C-pad left** and **D-pad right**/**C-pad right** buttons. The menu will display any available images from the list above, skipping images that don't exist.

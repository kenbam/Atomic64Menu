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

#### The 3D box
Z on a game page shows the box in 3D. It uses the back and the top from the list above. Larger pictures of the sides look sharper there, and are only used for this:

| File | Wide boxes | Japanese boxes |
|---|---|---|
| `box_front.nimg`, `box_back.nimg` | 320x220 | 200x280 |
| `box_top.nimg` | 320x44 | 200x44 |
| `box_left.nimg`, `box_right.nimg` | not used | 280x44 |

- They lie in the same folder as the other images of the game. Without `box_back.nimg` the others are not looked for.
- Text is stored so that it can be read. On a real Japanese box, the title starts at the top on the left side and at the bottom on the right side.
- Sides without a picture get the color of the edge of the front, with the title on the spine.

Make them on a PC, from a folder with large PNGs named `N/G/E/E/boxart_back.png` and so on (680 pixels wide or more is best):

`python tools/covers/make_box_sides.py scans D:/menu/metadata`

It needs only Python, and never replaces a file that is there. `--small` also makes the pictures for the game page where the card has none.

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

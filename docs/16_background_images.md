[Return to the index](./00_index.md)
## Background Images

### How to add a background image
Copy PNG pictures of 640x480 or smaller to `/menu/backgrounds` on the SD card. Press `START`, open **Settings** and choose **Background picture**. The menu shows each picture as you move over its name. `A` takes it, `B` keeps the old one, and **None** is black.

A picture in another folder works too: open it in the file list and press `A` twice.

If the picture in use is not one of `/menu/backgrounds`, the list shows it as **Your own**. When you choose another one or **None**, the menu keeps it there as `Your own.background`. To get rid of it, delete that file on a computer.

The menu keeps its own copy, so the PNG can go away afterwards. Without an Expansion Pak there is often not enough memory for a background, above all with a large library.

### Optional native sidecar
Background images can optionally include a native sidecar next to the PNG:

- `MyBackground.png`
- `MyBackground.png.nimg`

If the `.nimg` file exists, the menu uses it first for background preview and playlist background overrides. If it does not exist, the menu falls back to the PNG path.

The current runtime also accepts a direct native path for playlist/background overrides:

- `MyBackground.png.nimg`

So both of these are valid workflows:
- keep `MyBackground.png` and add `MyBackground.png.nimg`
- point an override directly at `MyBackground.png.nimg`

Generate the sidecar with:

- `tools/sc64/menu_assets.sh bg-native <input> <output.png.nimg>`

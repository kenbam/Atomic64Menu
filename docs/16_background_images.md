[Back to the index](./00_index.md)
# Background pictures

Copy PNG pictures of 640x480 or smaller to `/menu/backgrounds` on the SD card. Press `START`, open **Settings** and choose **Background picture**. The menu shows each picture as you move over its name. `A` takes it, `B` keeps the old one, and **None** is black.

A picture in another folder works too: open it in the file list and press `A` twice.

If the picture in use is not one of `/menu/backgrounds`, the list shows it as **Your own**. When you choose another one or **None**, the menu keeps it there as `Your own.background`. To get rid of it, delete that file on a computer.

Only the look Classic shows the picture. The others have their own background and use its memory. When you go back to Classic, the picture is there again.

The menu keeps its own copy, so the PNG can go away afterwards. Without an Expansion Pak there is often not enough memory for a background, above all with a large library.

## Make it load faster
A PNG takes the console a moment. The same picture as a `.nimg` file next to it, such as `Forest.png` and `Forest.png.nimg`, is there at once. Make both on a computer with `ffmpeg`:

    tools/sc64/menu_assets.sh bg photo.jpg Forest.png
    tools/sc64/menu_assets.sh bg-native photo.jpg Forest.png.nimg

The menu also works with the `.nimg` file alone, for example as the background of a [playlist](./20_playlists.md).

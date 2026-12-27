[Back to the index](./00_index.md)
# Music and visualizers

## Listen to a file
Open an MP3 file in the file list. `A` pauses, left and right skip, `B` stops.

## Music for the menu
Put MP3 or WAV64 files in `/menu/music` on the SD card. Press `Start`, open **Settings**, turn on **Music** and choose the file.
**Automatic** plays the file `menu` or `bgm` from that folder. A [playlist](./20_playlists.md) can have music of its own.

An MP3 with 32 kHz and 48 to 64 kbps is easy on the console. WAV64 needs less work to play and more space. The menu skips WAV64 files above 48 kHz.

`tools/sc64/menu_assets.sh` prepares music on a computer with `ffmpeg`:

    tools/sc64/menu_assets.sh music-mp3 song.flac song.mp3
    tools/sc64/menu_assets.sh music-wav64 song.mp3

WAV64 also needs `audioconv64` from libdragon, in the version the menu was built with. After an update of libdragon, convert these files again. The list of songs marks the ones that need it with "Convert again".

## Visualizers
Bars, Pulse Wash, Sunburst and Oscilloscope move with the music behind the menu. They are in the settings under **Appearance**.

## Sound effects
They are off at first. Turn them on in the settings under **Sound**.

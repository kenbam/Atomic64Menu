[Back to the index](./00_index.md)
# Music and visualizers

## Listen to music
Put MP3 or WAV64 files in `/menu/music` on the SD card, in folders if you like. Press `Start` and choose **Music** to see them. `A` plays one, and the other songs of its folder follow.
You can also open music in any other folder, in the file list.

| In the player | |
| --- | --- |
| `A` | Pause, and go on. |
| Up and down | Another song of the folder. |
| Left and right | Skip 5 seconds, with the C buttons a minute. Not in a WAV64. |
| `R` | Play this song in the menu from now on. |
| `Z` | A [visualizer](#visualizers) on the whole screen, the next one, and off again. |
| `B` | Back to the songs. The music of the player stops. |

A song that can't be played is left out. If you choose it yourself, the menu says what is wrong. If a folder has a song as MP3 and as WAV64 with the same name, the list shows the MP3.

## Music for the menu
Press `R` in the player, or press `Start`, open **Settings**, turn on **Music** and choose the file.
**Automatic** plays the file `menu` or `bgm` from that folder. A [playlist](./20_playlists.md) can have music of its own.

WAV64 keeps the menu smoother than MP3 and needs more space. This is how fast a cartridge zooms with an Expansion Pak and the look Atomic:

| Song | Frames per second |
| --- | --- |
| WAV64, 32 kHz, stereo | 56 to 60 |
| MP3, 22 kHz, mono, 64 kbps | 54 to 60 |
| MP3, 32 kHz, stereo, 48 kbps | 48 to 60 |

The menu skips WAV64 files above 48 kHz.

`tools/sc64/menu_assets.sh` prepares music on a computer with `ffmpeg`:

    tools/sc64/menu_assets.sh music-mp3 song.flac song.mp3
    tools/sc64/menu_assets.sh music-wav64 song.mp3

WAV64 also needs `audioconv64` from libdragon, in the version the menu was built with. After an update of libdragon, convert these files again. The list of songs marks the ones that need it with "Convert again".

## Visualizers
Bars, Pulse Wash, Sunburst and Oscilloscope move with the music behind the menu. They are in the settings under **Appearance**, for the look Classic.

In the player, `Z` shows Bars, Oscilloscope and Sunburst on the whole screen, in every look.

## Sound effects
They are off at first. Turn them on in the settings under **Sound**.

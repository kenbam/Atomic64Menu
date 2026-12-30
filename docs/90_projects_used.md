[Back to the index](./00_index.md)
# Projects and data this menu uses

Every project, file and data set from somebody else, with its version, its license and what it is for. The license texts that have to come along are in [licenses.txt](./licenses.txt), which is also in the package.

## The menu it is based on

[N64FlashcartMenu](https://github.com/n64brew/N64FlashcartMenu). Mateusz Faderewski (Polprzewodnikowy) began it, and built it with Robin Jones (NetworkFusion) and [many others](https://github.com/n64brew/N64FlashcartMenu/graphs/contributors). AGPL-3.0, like this menu. The two went separate ways after commit `2edd37f76` from December 3, 2025, shortly after its version 0.3.1. Later changes come over one by one, and `git log` names them.

## Inside the menu

| Project | Version | License | For |
| --- | --- | --- | --- |
| [Reality Development Kit](https://github.com/n64brew/realitydevkit) (RDK) by the N64brew community, the successor of [libdragon](https://github.com/DragonMinded/libdragon) by Jennifer Taylor, Giovanni Bajo, Dennis Heinze and others | `9f395229289d958aa879eb2206f86d0891c6b18e` | Unlicense | Everything that talks to the N64: picture, sound, controllers, files |
| [FatFs](https://elm-chan.org/fsw/ff/) by ChaN | R0.16 patch 2, in RDK | FatFs license, one condition | FAT32 and exFAT |
| [libcart](https://github.com/devwizard64/libcart) by devwizard | in libdragon | MIT-0 | The SD card slot of the flashcart |
| [newlib](https://sourceware.org/newlib/) and [GCC](https://gcc.gnu.org) | 4.4.0 of newlib, from the toolchain of RDK | BSD and similar, GPL-3.0 with the exception for programs built with it | C library and compiler |
| [libspng](https://github.com/randy408/libspng) by Randy | `272c9f29e5aea0241e1fe962d963e7632a1c04f0`, in `src/libs` | BSD 2-Clause | PNG pictures |
| [mini.c](https://github.com/univrsal/mini.c) by Alex (univrsal) | `6229658b9d275fb760bcee119104bdbd7873536e`, in `src/libs` | BSD 2-Clause | Settings files |
| [minimp3](https://github.com/lieff/minimp3) by lieff | `a86cb039a949337a271c7a342a73b3392628a882`, in `src/libs` | CC0 1.0 | MP3 music |
| [miniz](https://github.com/richgel999/miniz) by Rich Geldreich and others | `e0a40198bfa788b9e0c5e9670f2a45fdaed9bf04`, in `src/libs` | MIT | ZIP files and compressed pictures |
| [ares](https://github.com/ares-emulator/ares) by the ares team, Near and others | the file `mia/medium/nintendo-64.cpp`, commit not written down | ISC | The list of what each game saves to, in `src/menu/rom_info.c` |

[Suprapote](https://github.com/Suprapote) and others wrote parts of N64FlashcartMenu that are still in here. `git log` has all names.

### Fonts
All are under the SIL Open Font License 1.1.

| Font | Version | For |
| --- | --- | --- |
| [Firple](https://github.com/negset/Firple) by negset, from Fira Code and IBM Plex Sans JP | 6.200, `assets/fonts` | All text |
| [Alfa Slab One](https://github.com/google/fonts/tree/99c71a05dd6b9e1224bd42d3ecef52ad91f72f65/ofl/alfaslabone) by JM Solé | the commit in the link | Titles in a look |
| [Gochi Hand](https://github.com/google/fonts/tree/99c71a05dd6b9e1224bd42d3ecef52ad91f72f65/ofl/gochihand) by Juan Pablo del Peral | same commit | Handwriting in a look |
| [M PLUS Rounded 1c](https://github.com/google/fonts/tree/99c71a05dd6b9e1224bd42d3ecef52ad91f72f65/ofl/mplusrounded1c) by the Rounded M+ project | same commit | Text in a look |
| [Passion One](https://github.com/google/fonts/tree/99c71a05dd6b9e1224bd42d3ecef52ad91f72f65/ofl/passionone) by Fontstage | same commit | Titles in a look |

`assets/look/README.txt` has the checksums.

### Sounds

| File in `assets/sounds` | From | License |
| --- | --- | --- |
| `cursorsound.wav` | [Click Buttons UI Menu Sounds](https://pixabay.com/en/sound-effects/click-buttons-ui-menu-sounds-effects-button-7-203601/) by Skyscraper_seven | [Pixabay](https://pixabay.com/en/service/license-summary/) |
| `enter.wav`, `back.wav` | [Menu Button User Interface Pack](https://pixabay.com/en/sound-effects/menu-button-user-interface-pack-190041/) by Liecio | Pixabay |
| `error.wav` | [Error Call to Attention](https://pixabay.com/en/sound-effects/error-call-to-attention-129258/) by Universfield | Pixabay |
| `insert.wav`, `pickup.wav` | Made for this menu | AGPL-3.0 |
| `settings.wav`, `friday_*.wav` | Calculated by `assets/look/sounds.py` | AGPL-3.0 |

### Pictures and colors
- The pictures of the looks are drawn by `assets/look/pictures.py` and `atomic.py`.
- `assets/images/attract_a_button.png` is drawn by the script next to it.
- The logo in the screensaver **DVD Logo** is the Nintendo 64 logo in other colors. It belongs to Nintendo.
- The themes use the colors of [Solarized](https://github.com/altercation/solarized) (MIT), [Gruvbox](https://github.com/morhetz/gruvbox) (MIT/X11), [Nord](https://github.com/nordtheme/nord) (MIT), [Dracula](https://github.com/dracula/dracula-theme) (MIT), [Monokai](https://monokai.pro) by Wimer Hazenberg, [One Dark](https://github.com/atom/atom/tree/master/packages/one-dark-syntax) (MIT), [Tokyo Night](https://github.com/enkia/tokyo-night-vscode-theme) (MIT) and [Catppuccin](https://github.com/catppuccin/catppuccin) (MIT). Only the color values, no files.

## For building and testing

None of this is in the menu.

| Project | Version | License | For |
| --- | --- | --- | --- |
| [SummerCart64](https://github.com/Polprzewodnikowy/SummerCart64) by Mateusz Faderewski | 2.20.2 | GPL-3.0 | The flashcart itself, and `sc64deployer` to try a build |
| [Firmware that counts playtime](https://github.com/kenbam/SummerCart64/tree/expose-playtime-timer), from this project | `v2.20.3-playtime-timer.1`, commit `8566a2b` | GPL-3.0 | Optional, for exact playtime |
| [gopher64](https://github.com/gopher64/gopher64) by loganmc10, with [parallel-rdp](https://github.com/Themaister/parallel-rdp) (MIT) | v1.2.4, `d6c41d5bef0940e305eab866632537957a4ecdec` | GPL-3.0 | Tests in the emulator. `tools/emulator/gopher64.patch` and `testrig.rs` add what the tests need. |
| [Python](https://www.python.org) | 3.8 or newer | PSF | All tools |
| [NumPy](https://numpy.org) | any | BSD 3-Clause | Drawing the looks and their sounds |
| [ImageMagick](https://imagemagick.org), [Poppler](https://poppler.freedesktop.org) | any | ImageMagick license, GPL | Making manuals from PDFs |
| [FFmpeg](https://ffmpeg.org) | any | LGPL or GPL | Previews, and the pictures of this guide |
| [Doxygen](https://www.doxygen.nl) and [Debian](https://www.debian.org) | from Debian trixie | GPL-2.0, various | The code reference and the build container |

## In the downloads

### Texts and lists
The descriptions and trivia were written for this menu with the help of AI. Facts such as dates, publishers and numbers of players come from Wikipedia, [TheGamesDB](https://thegamesdb.net), GameFAQs, MobyGames and [OpenVGDB](https://github.com/OpenVGDB/OpenVGDB).

- [libretro-database](https://github.com/libretro/libretro-database), CC BY-SA 4.0: release dates.
- [libretro-dats](https://github.com/robloach/libretro-dats) 2026.11.14, no license: names and codes of the releases, as [No-Intro](https://no-intro.org) lists them. They are in `tools/setup/releases.json` and `tests/host/official_releases.txt`.
- [Internet Archive](https://archive.org/details/Nintendo64Manuals_201812): names, sizes and checksums of 205 scanned manuals in `tools/setup/manuals.json`. The manuals made from them are in [n64-menu-extras](https://github.com/kenbam/n64-menu-extras).

### Box art
The boxes belong to the publishers of the games. The pictures are in a project of their own, [n64-menu-extras](https://github.com/kenbam/n64-menu-extras), and `picture sources.csv` there says for each one where it is from.

- [n64-flashcart-menu-metadata](https://github.com/n64-tools/n64-flashcart-menu-metadata) v0.1.0, Unlicense.
- [libretro-thumbnails](https://github.com/libretro-thumbnails/Nintendo_-_Nintendo_64) for the Nintendo 64 and the 64DD, no license.
- Scans from [Nintendo64EVER](http://www.nintendo64ever.com), the Wiiflow cover collection and the Internet Archive.

## In the download with emulators

They are in `menu/emulators` of the download. The menu starts them and has no code of them. `tools/emulators` gets the source at these commits and builds it, and `emulators-source.zip` next to the download has all of it. `credits.txt` in the same folder has the licenses.

| Project | Version | License | For |
| --- | --- | --- | --- |
| [Atomic64 NES](https://github.com/kenbam/Atomic64NES), this project's fork of [Neon64 2.0](https://github.com/hcs64/neon64v2) by Adam Gashlin (hcs) | `b0090cf7a88b423119995a81dd3080850227e42c`, from `a0d110fe473f8d2a18741658a2b9fddc03259fa9` | ISC | NES. Built with the free boot code of RDK, and without two demos that have no license |
| [emu2413](https://github.com/digital-sound-antiques/emu2413) by Mitsutaka Okazaki | 1.7.1, `cfcf0386c8bc1eba283cd032c5e27e75ee10d94d` | MIT | In Atomic64 NES: its table of instruments for the FM sound of the VRC7 chip, which Nuke.YKT read out of a chip. The sound code itself is new, and follows what emu2413 shows about the chip. The license is in `credits.txt` and with the sources |
| [sodium64](https://github.com/kenbam/n64-snes), this project's fork of [sodium64](https://github.com/ironangelo/sodium64) by ironangelo, which continues [sodium64](https://github.com/Hydr8gon/sodium64) by Hydr8gon | `69cebb18676cd3e75acb817e90e0feeed24a3ae0`, from `89ecbde625223c7d8d1467764fc9f6c3078c1f8e` | GPL-3.0-or-later | SNES |
| [smsPlus64](https://github.com/kenbam/smsPlus64), this project's fork of [smsPlus64](https://github.com/fhoedemakers/smsplus64) by Frank Hoedemakers, which is based on SMS Plus by Charles MacDonald | `20e9096712611fe6ffda405068b3d75ffcecdf20`, from `80d9502bbb595072425d2b0acb4978ddd47ef9d2` | GPL-3.0 | Master System, Game Gear and SG-1000. The parts with a non-commercial license are replaced. Its `ORIGIN.md` lists where every file is from |
| [N64-Z80](https://github.com/mike-r129/N64-Z80) by mike-r129, made from [z80](https://github.com/superzazu/z80) by Nicolas Allemand | `db55991622bfba22ae04d7fa5e53fe006137f842` | MIT | The processor in smsPlus64 |
| [ed64-pro-pub](https://github.com/krikzz/ed64-pro-pub) by krikzz | as in smsPlus64 by Frank Hoedemakers | MIT | In smsPlus64, for the EverDrive-64 PRO |
| [Atomic64 Genesis](https://github.com/kenbam/Atomic64Genesis) by this project | `28b061823289edab3d3905fd5989770a9446b89d` | MIT | Genesis. Its README lists what it uses: m64k by Giovanni Bajo and mike-r129, N64-Z80 by mike-r129, z80 by Nicolas Allemand, ares by the ares team (MIT, ISC) |
| [Atomic64 Game Boy](https://github.com/kenbam/Atomic64GameBoy) by this project | `18b58387dada0ed0a41c85c1ab5725c55c2d7c00` | MIT | Game Boy and Game Boy Color. The CPU is from [gb64](https://github.com/lambertjamesd/gb64) by James Lambert, with changes by UsaRandom (MIT) |
| [Press-F-Ultra](https://github.com/celerizer/Press-F-Ultra) by Keith Bourdon (celerizer) | `3b9929445be3ac42cafafd81ff60532dee09b559` | MIT | Channel F |
| [libpressf](https://github.com/celerizer/libpressf) by Keith Bourdon | `bb7b54c0c93931057e315455f08cd077fea3a60d` | MIT | In Press-F-Ultra |
| [FastLZ](https://github.com/ariya/FastLZ) by Ariya Hidayat | `b1342dabcf5257ab303743c9332fe75e9147a011` | MIT | In Press-F-Ultra |
| [Tuffy](http://tulrich.com/fonts/) by Thatcher Ulrich, Karoly Barta and Michael Evans | in Press-F-Ultra | public domain | The font of Press-F-Ultra |
| [Reality Development Kit](https://github.com/n64brew/realitydevkit) | the same as for the menu | Unlicense | In all of them |
| [bass](https://github.com/ARM9/bass) by byuu (Near), with changes by ARM9 | `1d8cb37f40e6c9ffad4a11b2eab68852092226ae` | GPL-3.0 | Only to build Atomic64 NES |

## What you add yourself

The package has none of these.

- **An emulator for the Game Boy:** [gb64](https://github.com/lambertjamesd/gb64) by lambertjamesd (MIT, with parts of Nintendo's development kit in its builds). See [where to get it](./18_emulators.md).
- **Cheats:** the files of [Project64](https://github.com/project64/project64/tree/1bde8589e95478a7e82bfa67e84c3face0802e1b/Config/Cheats), GPL-2.0.
- **The IPL of the 64DD**, which belongs to Nintendo.

## Where facts and ideas are from

No code was taken from these.

- [N64brew Wiki](https://n64brew.dev), [micro-64.com](http://micro-64.com) and the N64 developer documents: how the console, the paks and the disks work.
- The screensavers 3D Pipes and Mystify are after the ones of Windows, and DVD Logo after the ones of DVD players.

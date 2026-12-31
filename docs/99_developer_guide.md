[Back to the index](./00_index.md)
# Building and testing the menu

## Build
The menu is written in C with the [Reality Development Kit](https://github.com/n64brew/realitydevkit) (RDK), the successor of [libdragon](https://github.com/DragonMinded/libdragon). It is a submodule at a fixed commit, in the folder `libdragon`.

The dev container in `.devcontainer` has everything, for Docker or Podman and an editor that supports it. Without it, use Linux or WSL:

1. Get the source with `git clone https://github.com/kenbam/Atomic64Menu`, and stay in that folder. You need `git`, `make`, a C compiler and Python.
2. Install the [toolchain of RDK](https://github.com/n64brew/realitydevkit/wiki/Installing-Reality-Dev-Kit) and set `N64_INST` to its folder.
3. Get the submodules and build the SDK from them:

       git submodule update --init
       cd libdragon && make clobber -j && make libdragon tools -j && make install tools-install -j && cd ..

4. Build the menu:

       make -j sc64 FLAGS=-DNDEBUG

The result is `output/sc64menu.n64`. Copy it to the top folder of the SD card, or try it over USB. After an update of the submodule, build the SDK again.
`src/libdragon/rsp_rdpq.S` replaces the same file of RDK. Two of its lines are different, and the comment at its top says why.

A release build (`-DNDEBUG`) stops if the source in the folder `libdragon` is not at the commit of the submodule, or if another version is installed. If the source is somewhere else,
set `LIBDRAGON_DIR`. Without git, set `LIBDRAGON_COMMIT` too.

`MENU_VERSION=...` sets the version on the screen **This menu**. More flags for `FLAGS`:

| Flag | What it does |
| --- | --- |
| `-DFEATURE_PERF_TRACE` | Logs memory and timing, and lets a script press the buttons over USB. The tests need it. |
| `-DFEATURE_AUTOLOAD_ROM_ENABLED` | Adds an option to a game that starts it with the console, in place of the menu. Holding `Start` on the first controller while turning the console on brings the menu. |
| `-DBETA_SETTINGS` | Shows settings that are not finished. |

## Try it over USB
Put `sc64deployer` from the [SummerCart64 releases](https://github.com/Polprzewodnikowy/SummerCart64/releases) in `tools/sc64`, build, and run `localdeploy.bat` on Windows.
`localdeploy.bat /d` also shows the output of `debugf`. In a container, run `sc64deployer server` outside of it and use `make run` or `make run-debug`.

Turn the console off before uploading a ROM over 50 MB. The running menu keeps data of the SD card at the end of that memory and could write a damaged copy back.

## Test
- `tests/host/run.sh` and `tests/host/state/run.sh` test the parts that run on a computer.
- `tools/emulator` runs the menu in an emulator without a window, with scripted buttons, pictures, and measured frame times. [How it works](../.claude/skills/emulator-test/SKILL.md).
- `tools/console/console.py` does the same on a real console. [How it works](../.claude/skills/console-test/SKILL.md).

## Speed
A frame has 16.7 ms for the CPU and as much for the RDP. Everything on the screen, reading the card and decoding music has to fit. These are the budgets, measured on a console:

| Work | Cost |
| --- | --- |
| Decoding and mixing an MP3 | 1.5 to 5 ms per frame, more in stereo |
| Decoding and mixing a WAV64 | 0.5 to 2 ms per frame |
| One command to the card, however small | 0.7 ms, and now and then 20 to 30 ms |
| Filling the screen | 1.1 ms of the RDP |
| Copying a picture over the whole screen | 8 ms of the RDP |
| A page of text | 8 ms of the RDP |
| Music that is decoded ahead | 740 ms |
| Free memory after the start without an Expansion Pak | about 300 KB |

So anything that takes more than a few milliseconds is split over several frames, and only what changed is drawn. `.claude/agents/review-performance.md` has the rules.

To measure, build with `FLAGS=-DFEATURE_PERF_TRACE` and run a script with `tools/console/console.py test`. Every `mark` in it prints the frames a second, the late frames, the longest frame, the time of the CPU and the RDP, and gaps in the
music. The emulator does not know what drawing costs, so numbers about speed only come from a console. The table in the README is from the console run of the version that is released.

`FLAGS="-DFEATURE_PERF_TRACE -DCANVAS_CHECK"` draws every frame a second time in full and reports each difference. `tests/host/fat` cuts the power, or fails, at each write of the older saves. `tests/host/state` cuts it between deleting the old file and renaming the new one, for settings, playtime and the saves of emulators.

## The pictures in the README
They are made in the emulator. `tools/pictures/make_card.py` makes a card image from a folder with games and box art, with a made-up history. For `label.webp` the folder also needs `menu/labels-large.pack`. Then

    make -j sc64 FLAGS=-DFEATURE_PERF_TRACE
    tools/pictures/make_pictures.py output/sc64menu.n64 card.img

makes everything in `docs/images` again, or only the scripts you name.

## The code
`doxygen` writes the documentation of the code to `output/docs`. The [changelog](../CHANGELOG.md) has what is new in each release.

`tools/setup/project.py` has the name and the address of the project. The Makefile, the menu and the tools take them from there.

## A release
The menu has its release here. Everything with scans is in [n64-menu-extras](https://github.com/kenbam/n64-menu-extras), so neither Git nor the build nor the tests need it. First the emulators, then all downloads:

    python tools/emulators/get.py SOURCES
    N64_INST=TOOLCHAIN tools/emulator/jail.sh bash tools/emulators/build.sh SOURCES BUILT
    python tools/emulators/make_zip.py SOURCES BUILT ZIPS
    python tools/setup/make_zip.py OUT --menu output/sc64menu.n64 --emulators ZIPS --art ART --manuals MANUALS

- `OUT/menu` goes into the release here, with the tag that is `RELEASE` in `tools/emulators/make_zip.py`. `OUT/extras` goes into the release in the other project.
- `OUT/box-art` is for the setup tool, a second release in the other project with a tag such as `box-art-1`. Create it with `gh release create --latest=false`, because the links go to the latest release. `tools/setup/box-art.json` has the tag, the sizes and the SHA-256. New pictures get the next tag, so that an older setup tool still finds the files it knows.
- Commit `box-art.json` and `emulators.json` before you set the tag.

`tools/emulators/sources.json` has the commits. Those of the project's own forks have to be on GitHub, and `python tools/emulators/check_forks.py` says if a fork has something newer. Only the first step uses the internet. The same commits give the same files, byte for byte. Read the changes before you move a commit, and start a game with an old save before you release. The second step writes down in `built-from.txt` what it built from, and the last one refuses an emulator that does not fit the commits or the sources. The last step writes `tools/setup/emulators.json`. It keeps the SHA-256 of their older versions there, so that the setup tool replaces those and never one from the user. `emulators-source.zip` belongs in each release, because the GPL wants the source next to the program.

The file in which an emulator keeps your place: [place-file](./development/place-file.md).

Notes about work that is not done: [ideas](./development/ideas.md), [still open](./development/still_open.md), and [the ULC codec for music](./development/ulc_music.md).

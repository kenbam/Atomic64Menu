[Return to the index](./00_index.md)
## File Browser
<!-- Could use a beauty screenshot here -->
The File Browser allows you to navigate and manage files on your N64 flashcart. Below are the key features and instructions on how to use the File Browser effectively.

### Features
- **File and folder navigation**: Browse through directories and files on your flashcart.
- **File operations**: Perform operations such as delete and show properties.
- **File information**: View detailed information about each file, including size and date modified.
- **Load files**: Load files from the file system.
- **Extract files**: Extract files from ZIP archives.
- **Switching tabs**: Switch between the file browser, favorites and history tabs.
- **Discover**: Get suggestions of what to play.
- **Playlist views**: Open `.m3u` playlists with fixed entries or metadata-driven smart rules.

### Usage Instructions
<!-- Maybe all the Control pages could be merged into this section? -->
1. **Navigating Files**:
    - Use the directional `Up` and `Down` buttons (`C-Up` and `C-Down` for fast scrolling) to move through the list of files and directories.
    - Press the `A` Button to open a directory or load a supported file.

2. **Performing File Operations**:
    - Highlight the file or directory you want to operate on.
    - Press the `R` Button to open the operations menu.
    - Select the desired operation (delete, show properties, set as default, extract) and follow the on-screen prompts.

3. **Viewing Settings menu**:
    - Press the `Z` Button to display the menu.

4. **Switching tabs**:
    - Press the `C-Right` and `C-Left` Buttons to switch between the tabs. In a grid of covers this works too.

5. **Extract files**:
    - Press the `A` Button on a ZIP file to open the archive.
    - Navigate to the file you want to extract.
    - Press the `A` button to open the file info and press `A` again to extract the file.

6. **Opening playlists**:
    - Press the `A` Button on an `.m3u` playlist to open it like a virtual folder.
    - Playlist files can mix explicit ROM paths with `#SC64_SMART_*` / `#SC64_FILTER_*` directives to auto-build a curated list from metadata.
    - A sibling text file named like the playlist with an underscore prefix, for example `_My Playlist.txt` next to `My Playlist.m3u`, appears as the first text entry when the playlist is opened.
    - When a playlist sets appearance overrides, those changes apply only while that playlist is open.

7. **Showing covers**:
    - Hold `Z` and press `C-Left` to switch between the list and a grid of covers, in any folder or playlist with games. The menu remembers the choice.
    - The grid is fast when the card has `menu/covers.pack`. Make it on a PC with `python tools/covers/make_cover_pack.py D:/` and run it again after adding games or box art. Without the file the grid still works, but it reads each ROM and image separately.
8. **Previews**:
    - The page of a game shows gameplay in place of the box art when the card has `menu/previews/<first digit>/<check code>.clip`. Make the files on a PC with `tools/emulator/library_test.py --clips` and `tools/previews/make_previews.py`.

8. **Finding something to play**:
    - The Discover tab shows rows of covers. `Up` and `Down` change the row, `Left` and `Right` the game, and `A` opens it.
        - **Continue playing**: the games you played last.
        - **Tonight**: four different games for the number of players that you choose with `R`. `L` picks others.
        - **Not played yet**: games you never started, or gave less than ten minutes. `L` picks others.
        - **Forgotten favorites**: your favorites, and games with more than half an hour of playtime, that you have not played for two months.
    - On the page of a game, `R` and **More like this** shows similar games and others by the same developer.
    - Versions of a game for other regions count as one game. The American one is suggested, then a translation, then the European one.
    - All of this needs `menu/library.idx`. Make it on a PC with `python tools/library/make_library_index.py D:/`, and run it again after adding games or changing metadata or playlists. The tab is hidden without the file.
    - Games in the playlists of the folders `Custom`, `Fun`, `History` and `Ranked` are suggested more often. Japanese games without a translation are only suggested if they are in two.

### Tips

- Make sure you regularly back up important files from the SD Card to your computer to avoid accidental loss.
- Familiarize yourself with the button layout to navigate and manage files efficiently.

### Troubleshooting

- If a file operation fails, make sure there is enough space on the SD card and that the file is not write-protected.
- For any issues not covered in this guide, refer to the troubleshooting section in the main manual or contact the support channels on Discord.

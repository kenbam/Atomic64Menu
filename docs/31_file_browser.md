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
- **Switching tabs**: Switch between the files, the history, the favorites, the playtime and Discover.
- **Search**: Find a game anywhere on the SD card.
- **Discover**: Get suggestions of what to play.
- **Playlist views**: Open `.m3u` playlists with fixed entries or metadata-driven smart rules.

### Usage Instructions
<!-- Maybe all the Control pages could be merged into this section? -->
1. **Navigating Files**:
    - Use the directional `Up` and `Down` buttons (`C-Up` and `C-Down` for fast scrolling) to move through the list of files and directories.
    - Press the `A` Button to open a directory or load a supported file.
    - Games in `menu/library.idx` show their title, the others the name of the file without what is in brackets. The version follows in gray, and the folder when two rows would look the same. At the right is when you played it last. `R` and **File info** shows the name of the file.
    - Press `L` for a random game. In the top folder it is one of the whole library.

2. **Performing File Operations**:
    - Highlight the file or directory you want to operate on.
    - Press the `R` Button to open the operations menu.
    - Select the desired operation (add to the favorites, sort, set as the folder to start in, delete, show the details, extract) and follow the on-screen prompts.

3. **Viewing Settings menu**:
    - Press the `Start` Button to display the menu. It opens over the current tab, and what you open from it goes back there.

4. **Switching tabs**:
    - Press `Left` and `Right` to switch between the tabs. In the grid use `C-Left` and `C-Right`.

5. **Extract files**:
    - Press the `A` Button on a ZIP file to open the archive.
    - Navigate to the file you want to extract.
    - Press the `A` button to open the file info and press `A` again to extract the file.

6. **Opening playlists**:
    - Press the `A` Button on an `.m3u` playlist to open it like a virtual folder.
    - Playlist files can mix explicit ROM paths with `#SC64_SMART_*` / `#SC64_FILTER_*` directives to auto-build a curated list from metadata.
    - A sibling text file named like the playlist with an underscore prefix, for example `_My Playlist.txt` next to `My Playlist.m3u`, appears as the first text entry when the playlist is opened.
    - When a playlist sets appearance overrides, those changes apply only while that playlist is open.

7. **List or grid**:
    - Press `Z` to switch between the list and a grid of covers, in Files, History, Favorites and Playtime. The menu of the `Start` button has it too. The choice counts for all of them, and the menu remembers it.
    - The D-pad moves by one cover, `C-Up` and `C-Down` by a page. Folders, and games without a cover, show their name. A folder stays a list if less than half of it has something to look at, like games of an emulator without pictures.
    - A playlist can ask for covers with `#SC64_VIEW=GRID`, or for a list with `#SC64_VIEW=LIST`. That counts until you press `Z` for the first time. From then on your choice counts everywhere.
    - Covers appear faster when the card has `menu/covers.pack`. Make it on a PC with `python tools/covers/make_cover_pack.py D:/` and run it again after adding games or box art. Without the file the menu reads each ROM and image separately.

8. **Previews**:
    - The page of a game shows gameplay in place of the box art when the card has `menu/previews/<first digit>/<check code>.clip`. Make the files on a PC with `tools/emulator/library_test.py --clips` and `tools/previews/make_previews.py`.

9. **Finding something to play**:
    - The Discover tab shows rows of covers. `Up` and `Down` change the row, `Left` and `Right` the game, and `A` opens it.
        - **Continue playing**: the games you played last.
        - **Tonight**: four different games for as many players as there are controllers. `R` changes the number until the power is off. `L` picks others.
        - **Not played yet**: games you never started, or gave less than ten minutes. `L` picks others.
        - **Forgotten favorites**: your favorites, and games with more than half an hour of playtime, that you have not played for two months.
    - `R` adds the game to the favorites or removes it, except in **Tonight**.
    - On the page of a game, `R` and **More like this** shows similar games and others by the same developer.
    - Versions of a game for other regions count as one game. The American one is suggested, then a translation, then the European one.
    - All of this needs `menu/library.idx`. Make it on a PC with `python tools/library/make_library_index.py D:/`, and run it again after adding games or changing metadata or playlists. The tab is hidden without the file. Games that are no longer on the card are not suggested.
    - Games in the playlists of the folders `Custom`, `Fun`, `History` and `Ranked` are suggested more often. Japanese games without a translation are only suggested if they are in two.

10. **Searching**:
    - Press `Start` and choose **Search...**. Move below the keyboard, or press `R`, to choose one of the games it found. When only one game is left, it is selected and `A` opens it. Left and right go back to the keyboard.
    - The search covers all games in `menu/library.idx`, and those in the open folder. Without that file it only covers the open folder.
    - Only letters that lead to a game are lit, and the cursor skips the others.
    - Type the start of any word of the name. Spaces, punctuation and accents don't matter: `MARIOKA`, `KART` and `64` all find Mario Kart 64.
    - Games you have played and favorites come first, then games for the region of your console.

### Tips

- Make sure you regularly back up important files from the SD Card to your computer to avoid accidental loss.
- Familiarize yourself with the button layout to navigate and manage files efficiently.

### Troubleshooting

- If a file operation fails, make sure there is enough space on the SD card and that the file is not write-protected.
- For any issues not covered in this guide, refer to the troubleshooting section in the main manual or contact the support channels on Discord.

[Return to the index](./00_index.md)
## Basic Controls
<!-- Could use a sample screenshot of the controller and labels here -->

#### Fast scroll
Press either the `C-Up` or `C-Down` buttons to scroll by pages, rather than by elements.

#### Search and settings
Press `START` on any tab for the search, the settings, the Controller Pak, the virtual paks and information about the menu, the flashcart and the console. `START` or `B` closes it. The date and time are in the settings.

#### Browser options
Press `R` for more about the selected file: add it to the favorites, show covers, sorting, what `L` picks from, the folder to start in, delete and its details. Delete asks first. In the history and the playtime list, `R` adds the selected game to the favorites or removes it.

#### Random game
`L` in a folder rolls on to one of its games. In the top folder it picks from the whole library: `A` opens the game, `L` picks another one. `R` and **L picks from** sets which games it can be. This needs `menu/library.idx`.

#### Screensaver
It starts on every screen, but not while the menu copies or reads something or asks before it deletes. Any button goes back, and does nothing else. In Attract Mode on a tab, `A` opens the game and left and right show another one. Manuals and texts wait at least five minutes.

Every third game of Attract Mode can arrive in a plain box, with a clue: which game is this? The box turns around after some seconds, or press `A` for the answer. A second `A` opens the game.

#### Pick up a game
Press `Z` on the page of a game to see its box in 3D. Turn it with the stick, `R` changes between the box and the cartridge, `A` plays, and `B` or `Z` puts it back. On the page of a 64DD disk it shows the box and the disk. This needs an Expansion Pak.

Turn the box around for a fact about the game, and turn it again for another one.

#### Facts
Games with a `trivia.txt` in their folder of `menu/metadata` have facts, one per line. The mark at the start of a line says where the menu shows it:

- `- ` everywhere: on the page, on the back of the box, and while the game loads if there is time to read it.
- `? ` the same, and as a clue in Attract Mode. It must not name the game.
- `+ ` only on the page, because it says too much for somebody who hasn't played the game yet.

### 64DD-related

Open a disk and press `A`. If it is an expansion disk, the menu finds the cartridge game by itself. On the page of a game that has an expansion disk, `START` runs both.

To change disks while playing, use the button on the flashcart. See [64DD](./17_64dd.md).

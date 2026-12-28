[Back to the index](./00_index.md)
# Players
When several people use the same console, each of them can have their own saves. Up to 8 players fit on a card.

Press `START`, choose Settings, then Players, then New player. The first time, the menu also asks who has played so far. All saves that are on the card stay with that player.

| Each player has their own | All players share |
| --- | --- |
| Saves of N64 games, mods and emulators | Games, pictures, manuals and music |
| [Older saves](./23_saves.md#older-saves) | Settings |
| [Virtual paks](./15_controller_paks.md) | Real Controller Paks and their backups |
| [Suspended games](./25_menu_in_the_game.md#suspend-a-game) | |
| Favorites, history and playtime | Cheats, the chosen mod and other settings of a game |
| | [64DD disks](./17_64dd.md), because a game saves into the disk image |

## Who's playing?
The menu asks when the N64 is turned on. The last player is selected, so `A` goes on as before. It doesn't ask after a game. If you turn off "Ask who's playing" in the settings, the N64 always starts with the first player.

To change the player later, press `START` on any tab and choose the last row. The page of a game says who is playing.

## Go on with somebody else's save
If you have no save of a game, but another player does, `R` on the page of the game has "Take a save from...". The save is copied. The other player keeps theirs, and from then on each of you has your own. The menu never replaces a save with this. If you started the game once and it never saved, the unused file goes to **Older saves** first, if there is room.

## Removing a player
Removing a player only takes them off the list. Their files stay on the card, and New player offers to bring them back. If somebody else has the name by then, they get a number. To delete them for good, delete the folders with the name of the player on a computer. The first player can't be removed.

## Files
The first player has the files that the menu always had, so an older menu still finds them. It doesn't know the other players and leaves their files alone. What you play with it counts for the first player.
Start this menu once after a game of another player before you go back to an older one, or the time of that game is lost.

Each of the others has a folder with a name such as `Alice - player K3F9Z`. The end is random, so that a new player never gets the files of one with the same name. Don't rename the folder, not even when the player gets another name.

    sd:/menu/players/list of players.ini
    sd:/menu/players/copy of players.ini
    sd:/menu/players/Alice - player K3F9Z/history.ini, playtime.ini, save_history, virtual_paks, suspended
    sd:/N64/saves/Alice - player K3F9Z/Game.sav

If the list is damaged, the menu uses the copy. Without a copy it shows the players whose folders are on the card and asks who plays before a game can start.

[Return to the index](./00_index.md)
## Controller Paks

The menu can back up a Controller Pak, put a backup on a pak, and give each game paks of its own on the SD card.

### Back up a Controller Pak
1. Put the pak in a controller.
2. In the file list, press `Start` and choose `Controller Pak`. It lists the saves on the pak. Left and right select another controller.
3. Press `A`.

The backup goes to `SD:/menu/pak_backups/`. Its name has the date and the first game on the pak, such as `Pak 2026-06-28 14.03 MARIO KART 64 +2.pak`.

`R` opens more options: restore, copy one save, delete one save, or erase the pak.

### Restore a backup
1. On the Controller Pak screen, press `R` and choose `Restore from the SD card`.
2. Choose a backup and press `A` to see the saves in it.
3. Press `A` to put it on the pak.

Earlier versions of the menu kept backups in `SD:/cpak_saves/`. The list shows them too, and the menu leaves them where they are. You can move them to `SD:/menu/pak_backups/` on a computer.

A whole backup replaces everything on the pak. A single save is added to what is there. You can also open `.pak`, `.mpk`, `.paknote` and `.mpkn` files in the file list. It hides `/menu`, so use `Restore from the SD card` for the backups there.

Don't delete `SD:/menu` when you install a new version. Your backups, virtual paks, older saves, history and playtime are in it.

Before the menu erases, deletes or replaces anything on a pak, it backs up the pak to the SD card. If that backup fails, the pak stays as it is. After writing, the menu reads the pak back to check it.

### Virtual paks
A virtual pak is a Controller Pak on the SD card. Each game can have four. You still need one real Controller Pak in controller 1, because that is where the game saves.

1. Open a game, press `R` and choose `Controller Pak`.
2. Choose `Virtual pak 1` to `4`, or `Use my own pak` to stop using one.
3. Start the game.

When the game starts, the menu copies what is on your pak to the SD card and puts the virtual pak on it. When you return to the menu, it saves the virtual pak and puts your own saves back. Leave the pak in the controller until then.

If the pak is not there when you return, the menu waits for it. Choose `B: Later` to go on without it. Putting the pak in later still works. `R: I lost this Controller Pak` stops the waiting. Progress from the last game is lost, and your own saves become a backup in `SD:/menu/pak_backups/`.

To see or delete virtual paks, press `Start` in the file list and choose `Virtual paks`. The files are in `SD:/menu/virtual_paks/`.

### What it can't do
- Turning the console off while a pak is being written leaves that pak half written. The backup is on the SD card. For a virtual pak, the menu finishes the work the next time it starts.
- A virtual pak only works in controller 1.

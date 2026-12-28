# Two games that share one save

Not built. `Game.nes`, `Game.gb`, `Game.sfc` and `Game.z64` in one folder all use `Game.sav`.

## What goes wrong
- NES, Game Boy and Master System saves all have 128 KB, SNES and N64 SRAM both have 32 KB, and N64 FlashRAM has 128 KB. One game loads the save of the other and can overwrite it.
- With different sizes, the smaller save is extended (the old one stays as `.sav.bak`). Then the game that needs the smaller size refuses to start.

It needs the same file name for two consoles in one folder. A card with about 6,600 games had none.

## Proposal
- The save of an emulated game that shares its name goes to `saves/nes/Game.sav`, also when the saves folder is turned off. No mod or ROM name can collide with it, and the older saves are found without further work because the name of the save stays.
- `.sfc` and `.smc` count as one console. Names are compared without upper and lower case. `.sms`, `.gg` and `.sg` count as one console too. The Channel F (`.chf`) can't save and doesn't count.
- If `saves/nes/Game.sav` exists, the NES game uses it. If no game of another console has the same name, nothing changes.
- Otherwise the menu asks at the start of either game, also the N64 game, before anything is loaded: whose save is `Game.sav`? The question says its date and size and when each game was last played.
- The save of the game that doesn't get `Game.sav` starts empty. `Game.sav` itself is never renamed, changed or deleted by this.

## What must hold
- The menu never decides by itself whose save it is. The older saves don't tell: they are made when a game starts, under the name of the game that starts, so the newest save of one game can match only the other.
- "There is no save" and "there is no other game" have to be sure. A read error stops the start, and `Game.sav.tmp` counts as a save (`safe_file_check`).
- If putting back an older save was interrupted, that is finished first (`save_history_keep` with the old path).
- `Game.sav` is copied before it is extended, and only the copy is extended. The copy survives a power cut, as in `save_history.c`.

An older menu or another one still uses `Game.sav`, so the two saves go separate ways after going back.

About two days with host tests that cut the power. The question on the page needs a design review.

# Two games that share one save

Not built. `Game.nes`, `Game.gb`, `Game.sfc` and `Game.z64` in one folder all use `Game.sav`.

## What goes wrong
- NES and Game Boy saves both have 128 KB, SNES and N64 SRAM both have 32 KB. One game loads the save of the other and can overwrite it.
- With different sizes, the smaller save is extended (the old one stays as `.sav.bak`). Then the N64 game refuses to start because the size is wrong.

It needs the same file name for two consoles in one folder. A card with about 6,600 games had none.

## Proposal
1. The N64 game always keeps `Game.sav`. `.sfc` and `.smc` count as one console.
2. If `Game.nes.sav` exists, the NES game uses it. The same goes for the other emulated consoles.
3. If no game of another console in the folder has the same name, nothing changes.
4. Otherwise the emulated game gets `Game.nes.sav`:
   - `Game.sav` is copied to it if it matches one of this game's older saves and none of the other game's.
   - If that is unclear, the page of the game asks once.
   - Without a `Game.sav` it starts empty.
5. `Game.sav` is never renamed, changed or deleted by this.
6. The older saves stay in their folder. It is named after the game id and the name of the save, so `game_save_t` needs the old name beside the new path.

## Still open
- A mod with the name `nes` would use the same file name.
- The copy must survive a power cut, as in `save_history.c`.

About two days with host tests that cut the power. The question on the page needs a design review.

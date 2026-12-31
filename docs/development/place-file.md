# The place of an emulator

An emulator can keep the player's place on the SD card without the menu running. The menu makes the file, reads it before the game starts and tells the emulator which sectors it has. The emulator writes only to those sectors and needs no file system. It works with the SummerCart64 only.

The menu's side is `src/menu/emulator_place.c`, the first emulator with it is Atomic64 Genesis (`n64/card.c`). All values are big-endian 32-bit words. A head has 16 words, and the last one is the checksum of the others: `h = 2166136261`, then `h = (h ^ word) * 16777619` for each.

## The file
`GAME-<hash of the game>.place` in the folder for suspended games, 771 sectors, never longer or shorter.

| Sector | Contents |
|---|---|
| 0 | Head: `A64P`, version 1, id (2 words, random), sectors of a slot (385) |
| 1 | Head of slot 1: `SLOT`, count, id (2), bytes (0x30000), sums of the body (2), sums of the game (2), layout, time, picture offset, picture size, emulator (`GENS`) |
| 2 to 385 | Body of slot 1, only the emulator knows what is in it |
| 386 | Head of slot 2 |
| 387 to 770 | Body of slot 2 |

The slot with the higher count is the newer one. A slot whose head has a wrong checksum or another id is empty. The sums are `a += word`, `b += a`. `layout` changes when the emulator can't read an older body any more.

## In cartridge memory
| Address | Contents |
|---|---|
| 0x10800000 | Note: `PLAC`, version 1, 1 to go on from the place, time (0 if unknown), 771, id (2), the sum `b` of the table |
| 0x10800200 | The sector on the card of each sector of the file, 771 words |
| 0x10801000 | A copy of the file |
| 0x10900000 | Free, for reading back what was written |

The emulator clears the note after it read it, so a note is never used twice. Without a note there is no file, and a place lasts until the console is off.

## What must hold
- Before each save the emulator reads sector 0 from the card. If it isn't the file with the id of the note, nothing is written, because the card was changed.
- A save goes to the older slot: first the body, which is read back and compared, then the head. If the power goes off in between, the other slot counts.
- The registers of the flashcart are locked again and the cartridge memory is read-only again after each access.
- Writing to cartridge memory has to be on while the card is read into it.

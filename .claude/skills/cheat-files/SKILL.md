---
name: cheat-files
description: Make the cheat files (.datel.txt) of a card for the exact version of each ROM, and check them in the emulator. Use when cheats do nothing or crash a game, when games were added to a card, or when a cheat list shows "Code 1" and "Code 2".
---

# Cheat files

A code is an address in the memory of one version of a game. Most lists on the web mix the versions. The files of Project64 are
sorted by the check codes in the header of the ROM, so they are the source.

## Make the files

1. Get `Config/Cheats` of https://github.com/project64/project64 at commit `1bde8589e95478a7e82bfa67e84c3face0802e1b`
   (2024-02-29). `git rev-parse HEAD:Config/Cheats` must say `48e8f574ac9145877d5a3e00743c228d20766b60`. Keep it outside of this
   repository. It is text and is only read as text, nothing in the Project64 repository gets built or run.
2. `python tools/cheats/make_cheat_files.py CARD Config/Cheats OUT --report report.tsv`. CARD is only read. For a card image, the
   first 64 bytes of each ROM next to the old cheat files are enough.
3. `python tools/cheats/choose_cheats.py OUT report.tsv CHOSEN` makes the short lists that go on the card. The best known games are
   in `best_games.txt`, chosen by hand. The others get up to 12 cheats, the most wanted first. Cheats that change what the game
   saves say so in their name.
4. Run the emulator check below with CHOSEN, then `choose_cheats.py` again with `--results RESULTS/results.jsonl`. Now only games
   that passed get a file. It prints the games whose old list stays on the card, decide about each of them. Look at the pictures, then copy these files over the card.

What the tool does with the lists:

- Leaves out what `src/boot/cheats.c` can't run (GameShark button, writes into the cheat engine, too large for it). The menu marks
  such cheats with "Can't run". `problem()` in `cheat_codes.py` and `cheats_get_size()` have the same rules, change both.
- Leaves out a cheat of Project64 that has the same addresses for two versions of a game while others of its cheats moved. Its
  Banjo-Kazooie V1.1 has the addresses of V1.0 for lives, eggs and feathers, and writes into the code of the game with them.
  When all addresses are the same in two versions, as in Perfect Dark, both lists stay out until `corrections.txt` has the version.
- Leaves out cheats that crash the game unless they are turned on later. The note in the database says so, and the menu turns
  cheats on before the game starts.
- Takes over `tools/cheats/corrections.txt`: wrong cheats of the database, right ones in their place, and a `note` for the player,
  for example about a level where the cheats stop. The menu shows the comment `# note: TEXT`, older menus skip it. The tool prints
  a line when a correction does nothing, or adds a cheat that a `without` takes out. If that is meant, write `again` before it.
- Makes one cheat for each choice, except for choices such as every item for every slot.
- Keeps the cheats of the old file when the database has fewer than 24 and at least a tenth of its addresses are in the old
  list as well. In merged lists it takes only the version that matches: the codes of a name are in the order of the versions.
- The menu remembers which cheats are on by name and codes, and finds one with a new name by its codes. Choices from before
  December 26, 2026 have no codes in them, a new name turns these cheats off.

## Correct the names

`tools/cheats/spelling.txt` has all corrections, for new files and old ones. Names of people, places and things need a source: the
text in the ROM or the database. For the old lists that stay on a card:

1. `python tools/cheats/correct_names.py LISTS OUT changes.tsv`, then read `changes.tsv`. It changes names and nothing else.
2. `python3 tests/host/cheat_programs/compare.py --names LISTS OUT` must say that 0 files differ.

## After a change to `cheat_list.c` or `cheats.c`

`python3 tests/host/cheat_programs/compare.py OLD NEW FILES` runs the code of two source trees on cheat files and prints every
cheat whose program for the engine differs. Get OLD with `git archive`. Run it over the lists of the card and those in `OUT`, and
have a reason for each line it prints. `cheat_codes.py` has to follow the same rules, `tests/host/test_cheat_lines.py` checks that.

## A ROM that no database knows

1. Dump the memory of the running game twice in the emulator (`dump`, with `RIG_4MB=1`) as `CHECK_CODE-1.ram` and `-2.ram`.
2. `python tools/cheats/decide_version.py DUMPS report.tsv CARD decided.json`. The code of a game names the addresses of its
   variables. A list for the right version hits many of them, one for another version hits as few as chance does.
   The right version came first for all 10 games with known codes this was tried on.
3. Make the files again with `--checked decided.json`. A low score does not prove that a list is wrong: codes for data that is
   only reached through pointers score nothing. Try these in the game.

## Check in the emulator

`python tools/cheats/check_in_game.py MENU_ROM CHOSEN report.tsv ROMS RESULTS` starts every game through the menu with all cheats
of its list on, presses Start and A for a minute and saves pictures. A game that crashes or stops drawing is tried again with half
of the cheats until the one to blame is known. It does not test that each cheat does what its name says.
Crashes are the `EXC` lines in `events.log`. Code 23 is normal. After a change to `cheat_engine.S` see the emulator-test skill. A picture has to show the effect:
a value that stays in memory only shows that the engine runs.

## Compare the addresses with the running game

A cheat with a wrong address often does nothing you notice, and still damages something. So compare every new list:

1. Dump the memory in the title screen, in play and a minute later as `CHECK_CODE-NAME.ram`. Addresses hold other things in each.
2. `python tools/cheats/check_addresses.py DUMPS OUT report.tsv` prints the cheats that write into machine code. Many do that on
   purpose, so a cheat stays until it is shown to be wrong. Look at the instructions around it before and after: a store that becomes
   `2400`, a jump to a routine of its own or a changed comparison is meant that way. It is wrong when the result is no instruction, when
   a plain number like 999 lands in a function, or when the game stops with it and not without it. Then look for the right address: lists
   of other regions are often the same with a fixed distance, and the code around it shows where the value is kept.
3. Look at what the other addresses hold in play: 2 lives where the screen shows 2. Turok's "Infinite Lives" was the arrows.

Some games keep the player at a different place in each level. Check the pointer to the player first, with a `D1` code before each
write, so that the cheat does nothing in other levels. Perfect Dark in `corrections.txt` does this.

## Check the cheat engine on a console

An emulator is not enough after a change to `src/boot`. A `cache` instruction with an odd address stopped every game with an `F1` code on
the console, and worked in the emulator. `tests/console/cheats` has a small game of our own for this. `starter.c` puts it into the memory of the SC64 and starts
it with the boot code of the menu and a list of codes. The game reports what it finds in its memory. Nothing is written to the card.

    cd tests/console/cheats
    make IPL3_ROM=game.z64          # a game with CIC 6102, only its IPL3 is used
    python3 check.py console *.z64  # needs SC64_DEPLOYER and CONSOLE_POWER, see the console-test skill

The IPL3 belongs to Nintendo, so don't share these ROMs. `all_codes` has one code of each kind. `late_vectors` writes its exception vectors like games that load that
code later. `clear_memory` clears the memory that the cheats are in, and `no_cheats` shows that the codes make the difference. Start each three times.
All of them also overwrite the cheats again and again while the game runs, and compare all registers once the engine has them back.
In an emulator, `run.sh` prints the same as `PAGE` lines, and `check.py log NAME events.log` compares them.

To find where a start stops, write a number to 0x133FE000 after each step, also in `cheat_engine.S`, and read it with `sc64deployer dump 0x033FE000 32 marks.bin`.
Not tested this way: the reset button, another CIC than 6102, and the addresses for Donkey Kong 64 and Perfect Dark.

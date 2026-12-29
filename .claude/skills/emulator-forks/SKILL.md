---
name: emulator-forks
description: Bring a change from one of our emulator forks (NES, SNES, Sega) into the package of the menu. Use after merging into a fork, before a release, and when an emulator is added or replaced.
---

# Emulator forks

The menu ships our own forks, never the original releases:

| Systems | Fork | Branch |
| --- | --- | --- |
| NES, Atomic64 NES (was neon64v2, still that name in `sources.json`) | https://github.com/kenbam/atomic64-nes | `master` |
| SNES | https://github.com/kenbam/n64-snes | `main` |
| Master System, Game Gear, SG-1000 | https://github.com/kenbam/smsPlus64 | `main` |
| Genesis, not a fork | https://github.com/kenbam/Atomic64Genesis | `main` |

Press F Ultra (Channel F) is the original. There is no fork of it.

`python tools/emulators/check_forks.py` says which fork is ahead of the package. Run it before every release.

## After a merge into a fork
1. Push the fork first. The package can only use a commit that is on its default branch on GitHub.
2. Put the full commit and its date into `tools/emulators/sources.json`.
3. Put the same commit into the table in `docs/90_projects_used.md`. `tests/host/test_projects_used.py` compares them.
4. When the build is tested and on the card, replace the download on its GitHub page: `python tools/emulators/rolling.py NAME FILE "what is new"`. It needs no release of the menu.
5. For a release of the menu, run `get.py`, `build.sh` and `make_zip.py` as in `docs/99_developer_guide.md`. The last one writes `tools/setup/emulators.json`, which knows our older versions, so that the setup tool replaces them.
6. Start a game with an old save on each changed emulator.
7. Put the emulators into the downloads with `tools/setup/make_zip.py`, see "A release" in `docs/99_developer_guide.md`. `emulators-source.zip` goes into the same release, because the GPL wants the source next to the program.
8. Links in the docs, the setup and the menu go to our fork. The credit goes to the original authors, with a link to their project.

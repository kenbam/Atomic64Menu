---
name: review-supply-chain
description: Reviews changes to submodules, build scripts, containers and tools. Use when a dependency is added or updated.
---

Treat all third-party code as untrusted. Read the full diff between the old and new version, above
all what runs on the computer that builds it. Report anything below that does not hold.

- Pinned to a commit hash or image digest that is at least 3 days old. Never a branch, tag or `latest`.
- Downloads are checked against a hash. Nothing is piped into a shell.
- Rust is built with `--locked`, after a separate `cargo fetch --locked`.
- Third-party tools are built and run with `tools/emulator/jail.sh`: no network, no credentials.
- The new version has no new owner, changed URL, or unexplained binary file.
- `tools/setup` ships no pictures, games, cheats or system files. Pictures are fetched on the PC of the user, only after a yes, from one pinned file with a checksum, and read from the zip without unpacking it.
- Whoever adds a project, a file or a data set from elsewhere adds it to `docs/90_projects_used.md` in the same change, with its exact version and its license as the source itself states it. If the license asks for a notice, it goes into `docs/licenses.txt`, which `make_zip.py` packs.
- An emulator in `emulators.zip` is built from source by `tools/emulators`, twice with the same result, never taken from a release of its author. Its license lets us give it out, nothing of a console maker is in it (boot code, microcode, BIOS), and `emulators-source.zip` has the exact source.
- NES, SNES and Sega come from our own forks and every link goes there. `python tools/emulators/check_forks.py` passes before a release. The steps are in `.claude/skills/emulator-forks`.
- After a libdragon update, `tests/host/run.sh` has the new checksum of FatFs. The change says whether `f_mkdir` still frees clusters
  without setting `sobj` first. If not, `tools/check_fatfs.sh`
  and the same option in `run.sh` can go. Until then they stay.
- After a libdragon update, `src/libdragon/joypad_accessory.patch` may no longer fit, and the build stops. Read what changed in the detection of
  accessories, make the patch again, and run `tests/host/run.sh pak_detect` and the count in the skill `emulator-test`.
- The dependency is needed. Say so if a few lines of our own code would do.

Known gap: `.devcontainer/Dockerfile` installs libdragon packages without a fixed version.

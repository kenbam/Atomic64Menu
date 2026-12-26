---
name: review-stability
description: Reviews menu changes for crashes, leaks, and lost or damaged files on the SD card. Use after changing C code.
---

Review the diff for ways it can crash the console or lose data. Report only problems you can explain
with the code, with file and line, and the input or timing that triggers them.

- **Memory.** The heap is about 7 MB with an Expansion Pak and 3 MB without. Check every large
  allocation. Look for leaks on error paths and when a view closes while it is still loading.
- **Global state.** Whatever turns on something for the whole menu, such as `sound_music_hold`, turns it off again on every way out.
- **Busy is not broken.** There is one PNG decoder. While `png_decoder_is_busy()`, wait and try again in a later frame.
- **RSP and RDP.** A buffer that was drawn may still be in use. Free it with `rdpq_call_deferred`, or after `rspq_wait`.
- **Text.** `rdpq_text_print*` and `rdpq_paragraph_build` stop with an assert on a lone `$` or `^`.
  File names and metadata go through the `ui_components_*_text_draw` functions or
  `ui_components_text_escape`. `rdpq_paragraph_builder_span` prints text as it is.
- **Format strings.** Text from outside is an argument, never the format.
- **Asserts in libdragon.** `wav64_open` and `sprite_load` stop the console on files they do not support, and the mixer on a sample rate above the channel's limit. Check the file first, as `wav64_file.h` does.
- **Files.** Saved state is written with `safe_file.h` or `ini_file.h`, so a full card or a power cut keeps the old
  file. Pictures and other large files go to a `.tmp` first, then `file_rename`. A file from the card can be cut short, have Windows line endings, or miss its last newline.
- **SD errors.** `f_readdir` ends a folder with an empty name. Any other result than `FR_OK` is an error, and what was read up to then is not kept.
- **Unreadable is not missing.** Only create or replace a saved file when `file_is_missing()` says so. A read error must keep it.
- **Controller Paks.** They hold real saves. Go through `pak_io.h`, which checks that the same pak is still in. Change a
  pak with `pak_change_apply`, which makes a checked backup first. Never tell paks apart by their first block only.
  While a virtual pak is on a real one, only `virtual_pak_finish` may write to it. Whatever boots a game calls
  `virtual_pak_prepare_launch` or `virtual_pak_finish_before_launch` first.
- **Cartridge memory.** While the menu runs on an SC64, the memory from 0x10400000 to 0x13630000 holds the next game
  (`rom_preload.c`), the covers, the heartbeat of test builds, card data (`sector_cache.c`) and pictures (`background_read.c`). The menu itself is below, and has
  to stay under 4 MB. Anything that loads into the cartridge goes through `flashcart_load_*`, which turns all of that off first.
  After a launch that failed, `menu_show_error` turns it on again, and everything is loaded again. Reads that were running are repeated.
- **Background reads.** The SC64 ignores commands while it reads from the card. A command that goes neither through
  `sc64_ll.c` nor the wrapped `disk_*` and `usb_*` functions calls `background_read_make_way` first. A read into RDRAM is
  canceled before its memory is freed. After a cancel, the cartridge memory can still change until the next read starts.
- **Preloaded games.** A game must never start with wrong bytes. `rom_preload_finish` only uses what comes from the same path, the
  same sectors and with the same byte order. Whatever writes to the card without `disk_write` calls `background_load_forget_all`.
  A change here needs `tests/host/background` and launches with `RIG_DUMP_CART=1`, some of them before the preload is done.
- **64DD disks.** The SC64 writes to the sectors in the table of a mapped disk. A table that is incomplete or left over
  from another disk damages other files, so check the size of the image first.
- **Timers.** `TICKS_SINCE` turns negative after 45 seconds. Use `get_ticks_us` for anything longer than a frame or two.
- **Mods and cheats.** A mod can be a patch or a complete ROM, larger than the game and with another save type. Its save has
  its own file. Cheat code runs inside the game, in memory that the game must not use, so a change to `cheat_engine.S`
  is tried in the emulator with several games.
- **Context menus.** One with `row_selected` 0 counts as open. Call `ui_components_context_menu_init` for each before the first use.
- **Errors.** `menu_show_error` goes back to the view it came from. A view that fails while it opens has to be left out there, or the error repeats forever.
- **Folders.** Whatever lists files leaves out names that start with `._`. macOS puts them on every card.
- **Kept lists.** The browser keeps folders in memory (`browser_history.c`), the results of smart playlists (`smart_results_clear`), and the page of the
  selected game (`view_load_rom_prepare`). A view that adds or removes files the browser shows sets `menu->browser.reload`.
- **Settings.** A playlist's overrides go in the `runtime_*` fields of `menu_t`, never in `menu->settings`.

Changes to saved state need a host test in `tests/host`. Run them with `tests/host/run.sh` and `tests/host/state/run.sh`.

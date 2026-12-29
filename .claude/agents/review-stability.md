---
name: review-stability
description: Reviews menu changes for crashes, leaks, and lost or damaged files on the SD card. Use after changing C code.
---

Review the diff for ways it can crash the console or lose data. Report only problems you can explain
with the code, with file and line, and the input or timing that triggers them.

- **Memory.** The heap is about 7 MB with an Expansion Pak and 3 MB without. Check every large
  allocation. Look for leaks on error paths and when a view closes while it is still loading.
  Free memory is in many pieces: a small allocation that stays between large ones keeps them apart. Names of a list go in `name_blocks.h`,
  and nothing on the screen may depend on one large piece without a way that needs only small ones.
  Memory of `surface_alloc` doesn't fit into the place of a surface of the same size that was freed: the alignment needs up to 100 bytes more.
  Large pictures that are replaced use `canvas_alloc_picture` and `canvas_free_picture`. Test with little free memory, because it works while a larger piece is left.
  Only Classic has the user's background picture, 600 KB, in memory. `ui_components_background_poll` frees it in the other looks, and `look_use` loads it again.
  Nothing else may load it while `look_is_active()`.
- **Global state.** Whatever turns on something for the whole menu, such as `sound_music_hold`, turns it off again on every way out.
- **Busy is not broken.** There is one PNG decoder. While `png_decoder_is_busy()`, wait and try again in a later frame.
- **Trying again.** After a read error, try again after a pause. For a file that is missing, too short or broken, never.
- **Buttons.** Views read `menu->actions`. The buttons of the controllers come from `pad.h`, which notes every press between two frames. `joypad_get_buttons_pressed` misses presses, because a timer polls too.
  A button may stay down forever, because something lies on a controller. Never wait until everything is released: call `actions_ignore_until_released`, which ignores only what is down.
  After work that stops the menu for long, call `pad_forget` before the result is shown. Otherwise an old press closes it.
- **Timers of RDK.** They stop the menu when 1000 calls are late, which is 10 seconds with interrupts off for the one in `pad.c`.
- **Vertical blank.** RDK allows 4 handlers for it, and test builds use up to 3. One more stops the menu.
- **RSP and RDP.** A buffer that was drawn may still be in use. Free it with `rdpq_call_deferred`, or after `rspq_wait`.
  After a block has run, the RSP writes the next commands into the rest of its memory. Before `rdpq_call_deferred` frees the block that
  ran last, call `canvas_leave_block`.
  Never use `rspq_block_begin_reuse`, record a new block instead. With recordings of different length, the emulator stopped after a few frames
  with "invalid terminator command in chain". The RSP was idle then, and all terminators were right until the recording began, so it
  happens while the CPU records. Which write does it isn't known. New blocks in the same places never crashed. RDK checks the terminators whenever it frees one.
  Recording a block without memory stops the menu, so check `memory_is_free` before a large one. Call `cover_pack_wait` before a cover is read or freed, because the cartridge may still write it.
- **Commands behind a SYNC_FULL.** An RDP that gets commands while a SYNC_FULL still runs can hang until the N64 is switched off. The sign
  that it is done is `DP_STATUS_PIPE_BUSY` going off. `DP_STATUS_BUSY` goes off earlier on the console, but not in the emulator, and RDK waits for that one.
  So the menu links its own copy, `src/libdragon/rsp_rdpq.S`. RDK has the same wait as libdragon, so the copy is still needed. Code that writes to the registers of the RDP itself needs the same wait.
- **Copy mode.** With a scissor that doesn't begin at 0, copy mode can hang the RDP of a console until it is switched off, and the emulator
  shows nothing wrong. A `canvas_custom` function calls `canvas_set_copy_mode` and copies only what is in its part. After the last copy comes
  `rdpq_sync_pipe`, before any scissor. RDK doesn't add it, because it says that a scissor needs none. In fill mode, a rectangle that
  begins left of the scissor is drawn wrong. The build with `RDP_CHECK=1` finds all three, see the skill `emulator-test`.
- **Commands behind a SYNC_FULL.** They hang the RDP if it isn't done. On a console BUSY goes off too early, only PIPE_BUSY tells, both measured.
  A test program hung a console that way, with the same status as a crash of the menu. `rdp_test.sh` has to pass after a change to drawing or to RDK.
- **Memory that the RDP still reads.** The emulator reads it too early to show a fault. Ask for a run with the settings of `rdp_vars.sh`, see the skill
  `emulator-test`: it finds memory that was changed or freed before the end of the frame.
- **Address of a picture.** The RDP reads pictures from addresses that are a multiple of 8, and the emulator draws others too. A part from `surface_make_sub`
  begins at `y0 * stride + x0 * bytes per pixel`, so round `x0` and `y0`. `strips_can_draw` stops test builds, `RDP_CHECK=1` finds the rest.
- **More than 256 lines in the texture memory.** A console puts line 257 over the first one, and the emulator doesn't. Only parts up to 4 pixels
  wide have room for that many. The copy of a scroll bar then showed its end at the top as well.
- **Raw commands.** RDK doesn't track what `rdpq_exec` runs, so a sync has to follow before it draws again.
- **Text.** `rdpq_text_print*` and `rdpq_paragraph_build` stop with an assert on a lone `$` or `^`.
  File names and metadata go through the `ui_components_*_text_draw` functions or
  `ui_components_text_escape`. `rdpq_paragraph_builder_span` prints text as it is.
  Before a call that draws text directly comes `rdpq_set_mode_standard`, because of what `render` in `canvas.c` says.
- **Addresses that are kept.** `rdpq_paragraph_builder_begin` keeps the address of its settings until `rdpq_paragraph_builder_end`, so they are never local to a
  function that returns before. `fonts_begin` copies them. The same goes for whatever a DMA, a timer, the mixer or a deferred call uses. The compiler doesn't
  warn, and it often works by luck. Test such a function in `tests/host/state` with `detect_stack_use_after_return=1`.
- **Format strings.** Text from outside is an argument, never the format.
- **Asserts in RDK.** `wav64_open` and `sprite_load` stop the console on files they do not support, and the mixer on a sample rate above the channel's limit. Check the file first, as `wav64_file.h` does. A song also stops it when a read comes back short, so it only gets one through `song_file_open`.
- **Files.** Saved state is written with `safe_file.h` or `ini_file.h`, so a full card or a power cut keeps the old
  file. Pictures and other large files go to a `.tmp` first, then `file_rename`. A file from the card can be cut short, have Windows line endings, or miss its last newline.
  A file that is written over many frames, such as the background picture, follows `own_background.c`.
  RDK stops the menu when a font, a sprite or a song is damaged, so a file from the card is checked first, as in `font_file.c` and `wav64_file.c`.
- **SD errors.** `f_readdir` ends a folder with an empty name. Any other result than `FR_OK` is an error, and what was read up to then is not kept. After a read error, FatFs refuses every read of that file until it is opened again.
- **Unreadable is not missing.** Only create or replace a saved file when `file_is_missing()` or `safe_file_check()` says so. A read error must keep it.
- **A card that stops.** `flashcart_init` checks that the card can be read. Later, `menu_run` shows the fault screen when a read or write failed and the card no longer answers. A view only says what is wrong with its own file.
- **Leaving a view.** Views clean up in their display function when `next_mode` is another view. Code outside a view sets `next_mode` and lets the view run once more. It never changes `menu->mode`.
- **Playtime.** The flashcart keeps the seconds of the last game until `playtime.ini` has them, with the same `tracker` line. A game only starts a new count when that is done. A game that is in no player's list and not the newest history entry could not be saved when it started: the menu tells the player, and when another game starts, its time moves to `playtime_waiting.txt`, one file for all players, until the same game starts again. An `added=` line in `playtime.ini` names the session that was just taken from there, so a cut between the two files doesn't count it twice.
- **The start of a game.** All views start one through `launch_record`, which adds it to the history and starts its time. If the card fails for a few seconds, it asks the player before a game starts that nobody can save. No time is dropped without a message from `playtime_take_problem`.
- **Playtime per month.** A session stays in `playtime.ini` until the file with the months has it. Its first line names every session of its own that
  `playtime.ini` may still list, or that one counts again. A session only leaves the list in memory once `playtime.ini` was saved without it. The file is written in `playtime_poll`, a few milliseconds per frame and never before the first picture. Whatever changes the sessions stops it first. It is next to the path that `playtime_init` gets, and too large to stay in memory.
- **Game saves.** Only `save_history_restore` replaces a save file, because it keeps the present one first. Before that it reads the
  copy, since a name with the right checksum proves nothing. Whatever starts a game with a save calls `save_history_keep` before
  `flashcart_load_save`, and starts the game even if that fails, but not when it returns `SAVE_KEEP_UNFINISHED`. A marker file only says
  which copies a save can be a mix of. Never write to a save because of it without comparing the contents, and never delete a copy that a marker names. If a start fails after the save was loaded, set the save type to none.
- **Two Game Boy emulators.** Neither can read a save of the other. `cart_load_choose_emulator` comes before any path of a save, and the title in the
  emulator decides the name, never the file or the setting. The new one's is the whole name of the game and `.atomic`, and nothing else may make a file
  that ends like that. Try changes with `tests/host/state/test_game_boy_saves.c`.
- **Genesis games.** Atomic64 Genesis has no save: no save type, no path, nothing in the saves folder. It always reads 2 MB (2,097,664 bytes for an `.smd`) from 0x200000, so `cart_load.c` fills what follows a smaller game with `FF`. `.md` and `.bin` also name other files: a folder list decides from the extension, and only the page (`genesis_header_check`) reads the file. Try changes with `tests/host/state/test_genesis_header.c`.
- **Players.** No path of a save, an older save, a virtual pak, the history, the favorites or the playtime is built without the player:
  saves come from `save_path_create`, everything in `menu` from `players_get_path`. A new file with something personal belongs there and
  in `open_files` in `player_start.c`. The first player's paths never change. Whatever boots a game, or writes to a pak for it, asks
  `player_get_problem` first. Nobody else may be chosen while `flashcart_save_is_open()`. Names of folders are never used again or
  shown on the screen. Try changes with `tests/host/fat/test_players_cuts.c`.
- **Losing power.** A rename can leave two names for the same data, and deleting one damages the other, so call `file_drop_second_name`
  first. On exFAT, creating, renaming or deleting a file can leave half an entry, and nothing after it in the folder is found. Names
  with 16 to 30 letters prevent that in a folder of our own. In the folder of the saves, replace a save with `file_overwrite`.
  The empty save of a first start is made by `blank_save.c` without a `.tmp`, so an empty or short file of only 0xFF counts as missing.
  Try changes with `tests/host/fat/test_save_history_cuts.c` and `test_blank_save.c`.
- **Damaged folders.** RDK stops the console on `FR_INT_ERR`, which FatFs returns for half an entry or a broken chain of clusters.
  `fat_errors.c` turns it into a read error, for `fopen` and everything after it. A new FatFs function that RDK calls needs the same.
  List folders with `directory_first` and `directory_next`, and ask for files with `file_get_state` or `file_get_details`. `tests/host/run.sh`
  finds direct calls. After `DIRECTORY_ERROR` with `is_damaged`, trying again is pointless: use what was found, but call nothing missing. The menu
  names the folder to the player once, see `directory_take_damaged`. `fopen` with "wb" fails on a leftover file whose clusters count as
  free, so call `file_recreate` first.
- **Controller Paks.** They hold real saves. Go through `pak_io.h`, which checks that the same pak is still in. Change a
  pak with `pak_change_apply`, which makes a checked backup first. Never tell paks apart by their first block only.
  While a virtual pak is on a real one, only `virtual_pak_finish` may write to it. Whatever boots a game calls
  `virtual_pak_prepare_launch` or `virtual_pak_finish_before_launch` first.
- **Nobody asked for a write.** The menu writes to a pak only when the user asks for it. Finding out what is in a controller, showing what
  is on a pak, and starting the menu only read. A write to 0x8000 counts too: some paks without banks take it for their first block.
  `src/libdragon/joypad_accessory.patch` recognizes a formatted pak by its ID. Only without a valid one does RDK's test write to the first
  block and put it back. The one exception is the way back from a virtual pak, which `virtual_pak_finish` does by itself. Never call `cpak_*`
  or `cpakfs_*`: they count banks by writing to each.
- **Banks of a pak.** The ID can name too many or too few, and a game or RESET can leave another bank selected. Whatever writes to a pak starts
  with `open_pak_find` and at least 1 bank: it selects the first one, and counts them if reading can't tell how many there are. That writes
  too, so it belongs behind a question to the user. Only `virtual_pak_finish` does it to paks that may be unrelated, once for each controller
  and start of the menu. Look for the marker of a virtual pak before a bank is selected: on a pak without banks,
  selecting one overwrites the marker, and the player's saves can't be put back. A change here runs `tests/host/run.sh paks`, once with
  `ALL_STEPS=1`, and `tests/host/state/run.sh`, where `test_virtual_pak.c` has the power cuts.
- **Cartridge memory.** While the menu runs on an SC64, the memory from 0x10400000 to 0x13630000 holds the next game
  (`rom_preload.c`), the covers, the heartbeat of test builds, card data (`sector_cache.c`) and pictures (`background_read.c`). The menu itself is below, and has
  to stay under 4 MB. Anything that loads into the cartridge goes through `flashcart_load_*`, which turns all of that off first.
  After a launch that failed, `menu_show_error` or `load_failure_show` turns it on again, and everything is loaded again. Reads that were running are repeated.
  After a game was suspended, the only copy of the player's place is in there too. Every way to write there asks `cart_memory_may_write`,
  which says no from the start of the menu until `cart_memory_release`. Only the code that looks for a suspended game or stores it calls that.
  The host tests fail if a new file writes by itself, see `tests/host/cart_writes.txt`.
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
  is tried with `tools/cheats/check_handler.py`. It goes around the words in `ipl3_words.h`: some games check those and stop.
  Cheats never start together with a mod for which `rom_mod_is_rebuilt()` is true. A game whose cheats are on never starts without them unless the player
  said so: `cheat_loader_finish` and `cheat_list_load` tell an error from a file without cheats.
- **What only the console refuses.** Emulators accept some machine code that stops a real N64. Ours knows the two cases here. In `src/boot` and in code that is written
  at run time, check that the address of a `cache` instruction is a multiple of 4 (RDK's functions round it down themselves). An exception handler must not store to the watched address
  while WatchLo is set: the CPU raises the watch exception after the `eret`. A change to `src/boot` runs `tests/console/cheats` on a console before a release.
- **Code that interrupts a game.** It saves registers with `sd` and restores them with `ld`, on every way out, and HI and LO if it multiplies.
  Games keep 64-bit values in registers, and `sw` and `lw` lose the upper half. Only `$k0` and `$k1` are free. The build runs `tools/check_handlers.py`
  on the handlers of the cheat engine. A new handler belongs in that call in the Makefile.
- **Context menus.** One with `row_selected` 0 counts as open. Call `ui_components_context_menu_init` for each before the first use.
- **Errors.** `menu_show_error` goes back to the view it came from. A view that fails while it opens has to be left out there, or the error repeats forever.
  A game or disk that fails to load stays on its page and uses `load_failure.h`, which offers another try.
- **Folders.** Whatever lists files leaves out names that start with `._`. macOS puts them on every card.
- **Kept lists.** The browser keeps folders in memory (`browser_history.c`), the results of smart playlists (`smart_results_clear`), and the page of the
  selected game (`view_load_rom_prepare`). A view that adds or removes files the browser shows sets `menu->browser.reload`.
- **A dead card.** `sector_cache_card_is_dead` forgets the failure when it is asked. In the main loop only `card_tasks_watch` asks, everything else looks at `menu->fault`.
- **Missing games.** The library can name files that are gone. Whatever suggests a game asks `library_check_is_missing`, and only a folder that was read to the end makes a game missing. Whatever writes a game file calls `library_check_set_there`.
- **The setup tool.** `tools/setup_card.py` writes only what `ALLOWED` in `tools/setup/card.py` names, and never a file that the user changed or deleted. `tests/host/test_setup_card.py` stops it at every file.
- **The list of games.** `library_maker.c` and `tools/library/make_library_index.py` have to make the same list for the same card. Change both, and
  `tests/host/fat/test_make_list.py` compares them. `library.idx` is only written under a new name, after a walk without a read error, and read back before it takes the place of the old one. If the old one doesn't fit into memory, or memory runs out, nothing is written. The number of a game and pointers to
  it stay valid while the menu runs, but `library_index_count()` grows, so whatever has one entry per game looks at it again.
- **Texts about games.** Their places and order are in `game_texts_open` and, for the tools, in `tools/library/game_texts.py`. Change both, and `tests/host/texts/test_text_order.py`. What `metadata.ini` can say is in `tests/host/texts/metadata.txt`, which both read.
- **Screensaver.** It starts over any screen and that screen stays in memory. A view that reads, searches, copies, or asks before it deletes calls
  `screensaver_keep_awake()` in each of those frames. A new style that allocates has to be in `has_memory_for`.
- **Going back.** What the Start menu opens returns to `menu->tab`, not to `MENU_MODE_BROWSER`.
- **First view.** The menu can start on any tab, so a view can't rely on what `view_browser_init` loads.
- **Safe start.** `menu->safe_start` is set before anything of the player is read. Whatever the menu reads or shows at the start by the player's choice, or reads ahead, checks it.
  It never changes `menu->settings`, and no setting is saved unless the player changes it. The settings don't preview a look or picture then, because it could be what stops the menu.
- **Settings.** What a setting changes outside `settings_t` is done in `menu_apply_settings`, for the start and for a reset. A preview in a context menu never changes the setting.
  A playlist's overrides go in the `runtime_*` fields of `menu_t`, never in `menu->settings`.

Changes to saved state need a host test in `tests/host`. Run them with `tests/host/run.sh` and `tests/host/state/run.sh`.
`tests/host/run.sh --list` prints the parts it can run alone. A file that `test_save_history_cuts.c` starts to include has to be added there.

---
name: review-performance
description: Reviews menu changes for dropped frames, audio gaps and slow SD access. Use after changing anything that runs per frame, reads the card, or plays sound.
---

Review the diff for things that make the menu stutter. Report only problems you can explain with the
code, with file and line, and what the user would notice.

The menu runs at 60 fps, so a frame has 16.7 ms for everything, and an MP3 takes about 20% of it, in half frames of up to 5 ms.

- **SD access.** One command costs about 0.7 ms, however small. A real card also stalls for 20-30 ms
  now and then, so the number of commands matters more than their size. Reads need a buffer of several KB or one large read. Never look up files on every frame. Listing a folder once beats many `file_exists` calls.
  Large files that are not needed at once are read with `async_file.h`, or `background_load.h` into cartridge memory. More than 128 KB in one `async_file_read` stops the menu instead, so read it in parts. Everything
  else that needs the card waits for a read that runs, up to 7 ms for 128 KB. So start speculative reads last in a frame.
  With 2 KB clusters, FatFs reads 600 sectors of the FAT to get 150 MB into a file, again for each jump back. Before a jump in a file that can be larger than 4 MB, call `file_seek()` once per frame until it is done. Those two do it already.
  Each place where the clusters of a file are not in a row can take 0.7 ms, even with the FAT in cartridge memory. So `file_seek()` stops after 3 ms, and `async_file_go_to()` comes before an `async_file_read_now()` far into a file.
  Pages of manuals and the scans of boxes only go through `manual_cache.h`, which decides what stays in memory.
- **Big folders.** Opening a file searches its folder from the start, 10 ms for 600 files even when all of it is cached, and
  a file that isn't there costs the most, so check for one file per frame. Listing them takes 50 ms. Ask `config_names.h`, `library_index.h`
  or `manuals.h` first,
  and read ahead with `read_ahead.h` or `folder_list.h`. The emulator doesn't show these times.
- **Lists.** Nothing goes through the whole library, or the card, once for each entry of a list. Go through it once and look the entries up
  in the result, like `library_index_find_folders`. Think of 1000 folders and 2000 games.
- **Cartridge memory.** Tables are built in RAM and written with `pi_dma_write_data` in blocks. `io_write` for each word took
  0.4 seconds for the sector table of a 64DD disk.
- **Work in one frame.** Anything over a few milliseconds is split: box art in
  `ui_components_boxart_poll`, the page of a game in `continue_page` (a step opens a file, reads it or works on it, never two of these), cheat files in `cheat_loader_continue` (only the cheats that are on, a whole list needs 2 MB), backgrounds in `io_poll`, PNG in `png_decoder_poll`, searches by time slice,
  the list of games in `library_check.c` (only between frames that have time, and one short turn of several while music plays).
- **Sound.** The music buffer holds about 740 ms. Long operations call `sound_poll_if_low`. During a game start the music is faded out, and
  `sector_cache_on_access` draws a frame during card access. What it calls must never use the card, and every way out turns it off.
  Work that writes one block per frame and can wait asks `sound_allows_card_work` first, and writes 8 KB at most. So does work that
  reads the card in every frame after the start: with a slow card, the count of the free space stopped the music there.
  Only a thumbnail is written in one go. New folders are made with
  `sector_cache_make_directory`, because `f_mkdir` clears them one sector at a time.
- **What `sound_poll` waits for.** `mixer_poll` uses the high priority queue of the RSP and waits for it. The RSP can't switch while a drawing
  command waits for the RDP, so the CPU waits for the drawing: 3 ms per frame in a held scroll, and up to 7 ms in one call. The sound is often blamed for
  a slow picture. Handing over the mix and collecting it in the next frame saves 1.5 ms of CPU time per frame, but then the RSP may
  still read a song that is being closed. Tried on the console with a stereo MP3 and left out: the turning 3D box stayed at 54.7 fps, and
  the buffer ran dry twice there (never below 360 ms without it). Pages one after another went from 55.6 to 57.0 fps, one run each.
- **Per-frame allocation and text layout.** Text that does not change is laid out once and kept. `canvas_line` keeps the last 48
  layouts and writes the commands for the RDP itself, 0.7 ms for a full list. libdragon took 8 ms. That works for the default font and
  textures that fit in the texture memory. The fonts of the looks, Japanese letters and `canvas_text` go through libdragon.
- **The first frame of a page.** It lays out new texts, records everything and draws the whole screen, which is over 33 ms if nothing is done
  about it. A list in Atomic shows its names first and the rest from the selected row outwards, see `detail_rows`. What a tab looks up about its games
  waits until a row needs it.
- **Time.** Animations and repeats use `ui_clock.h`. Counting frames is a bug, the frame rate varies.
  `TICKS_SINCE` is negative from 46 to 92 seconds. If the start can be that long ago, compare as `uint32_t`.
- **Drawing.** Views draw through `canvas.h`, which skips what is already on the screen. A view that calls
  `rdpq_*` directly is wrong, except inside a `canvas_custom` function. What such a function draws has to follow from
  its data alone, and stay in its area. On a console the full background costs 8 ms and a blended area costs a third more,
  so nothing that covers much of the screen may change in every frame. The exception is a background with `is_background_fast`,
  like the melting shell of Atomic: the canvas then keeps everything that stays the same in blocks. Drawing it takes about 15 ms and copying the
  last frame 8 ms, so the shell changes in every second frame, and waits 0.2 seconds after a press. Wide rectangles matter there:
  each line of a rectangle or a texture load costs the RDP extra, however short it is. Memory of an image is freed with
  `canvas_call_deferred`, never directly. It is back one or two frames later, so code that frees something to make room must wait for that
  before it frees more.
- **When a frame is sent.** `canvas.c` first collects the whole frame and sends it at the end, because the CPU waits longer for the memory
  while the RDP draws. Only the background and what is copied from the last frame go first, see `send_early`: they are large and quickly
  recorded. On a console, Atomic then lost up to 6 frames fewer in 8 seconds of page jumps. Copy mode has its own rule, see `review-stability`.
- **Drawing inside the mixer.** `sound_poll` reads songs, and libdragon stops the console if something is drawn meanwhile. The step of
  `sector_cache_on_access` is off during that time. Nothing else that the card calls may draw.
- **What a drawing function costs the CPU.** `rdpq_tex_blit` with `filtering` takes about 190 us for each piece, however small, because it
  draws triangles. `rdpq_tex_upload_sub` and `rdpq_texture_rectangle_scaled` take 55 us, but a rectangle ignores the fraction of its corner,
  so the picture in it moves by up to a pixel. `draw_strips` in `poster_art.c` gives the same pixels as `rdpq_tex_blit` with `filtering` for less. Each separate damaged area draws everything in it again and
  costs 1-2 ms on a full screen. Commands have to keep their order from frame to frame: a row that moves to the end makes the whole list change.
- **Work that can wait.** Covers and the page of the selected game are only prepared if `menu_frame_has_time`. A single
  file opened in a folder of 600 costs 16 ms of CPU time in FatFs, so do one per frame. Change settings with
  `settings_save_soon`: writing them takes over 100 ms.
- **Memory on 4 MB.** The program itself takes most of it. `MEMORY_LIMIT` in the Makefile stops the build when it grows
  too much. Before raising it, look for static arrays that can be allocated while they are needed, and add slow code to
  `SMALL_SRCS`. Code that runs for each pixel, sample or sector goes in `FAST_OBJS`, after a measurement on the console.
  `tools/emulator/memory_test.sh` has to pass. What is only kept to be faster checks `memory_is_free`
  and gives way to what is on the screen. Caches that live long keep hashes or fixed arrays: a small string on the
  heap for each opened game splits the memory until no cover fits any more. Names and paths of a list go into
  `name_blocks`. Nothing asks for a large piece "to be safe": 200 KB can be free in pieces of 27 KB.
- **Where the code is.** Two functions 16 KB apart push each other out of the instruction cache. One commit that didn't touch the 3D box moved two of its functions
  onto each other, and the box took 2 ms more per frame. `src/hot_code.ld` puts the code of the box together. A change that is slower or faster
  for no visible reason is first checked with `tools/emulator/cache_lines.py` on both builds.
  A small function that calls another one for every letter is the worst case: `has_words` and `strncasecmp` cost 2 ms per frame in most builds and 6 ms
  in some. So a loop over text compares the first letter itself, and what a list shows about a name is worked out once per entry.
- **Only new pictures.** After a frame that is new everywhere, the next one mustn't copy the whole screen to another buffer: that takes the RDP 10 ms.
  `canvas_show()` keeps such a buffer. So only `canvas.c` calls `display_try_get()` and `display_get()`, everything else the ones in `canvas.h`.
  Otherwise nothing new gets on the screen while one is kept: a progress bar stands still. Search all of `src` for it.
- **Triangles over a large area.** Drawing the plastic of the Atomic look with one more triangle took the RDP 10.6 ms where it was 7.3.
- **Uncached memory.** The CPU never mixes or copies sample by sample in an uncached buffer.

Numbers about speed in the README come from a console run of the version that is released, with version and date, or they go.

Where the linker puts the code changes the time of a page by 0.2 to 0.6 ms on the console, with the same source. So a smaller difference
between two builds says nothing. A fixed order of the functions was tried, and made the tabs and History slower.

If the change claims to be faster, check it with the `console-test` skill, before and after. Without a console,
use `emulator-test`, but it does not know what drawing costs. Count the pixels: the RDP is the limit at 640x480.

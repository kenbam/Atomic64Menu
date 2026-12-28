/* The code that draws a 3D box in every frame, first in the program and behind each other. It fits into the instruction cache
   of 16 KB, so no two of these functions push each other out, whatever else changes in the program. Only their place
   in the program decides that: without this list the same code cost up to 3 ms more per frame in some builds.

   Made from a trace of tools/emulator/cache_lines.py, which also shows whether a change here helps. Most used first.
   The build stops when a function here is gone or no longer in its place, see tools/check_hot_code.py. Their names have to be the only ones of that name in the program.
   Functions of newlib have no section of their own, so their file is named and the comment behind it has the name. */
.text : {
    *(.boot)
    *(.text.rdpq_triangle_rsp)
    *(.text.draw_triangle .text.draw_triangle.*)
    *(.text.scene3d_image .text.scene3d_image.*)
    *(.text.place_vertex .text.place_vertex.*)
    *(.text.floorf)
    *libm.a:*floor.o(.text)      /* floor */
    *libm.a:*floorf.o(.text)
    *(.text.get_light .text.get_light.*)
    *(.text.add_floor .text.add_floor.*)
    *(.text.to_world .text.to_world.*)
    *(.text.get_corners .text.get_corners.*)
    *(.text.scene3d_polygon .text.scene3d_polygon.*)
    *(.text.__rdpq_block_update .text.__rdpq_autosync_change .text.__rdpq_write8 .text.__rdpq_block_reserve)
    *(.text.__rdpq_block_next_buffer .text.__rdpq_fixup_write8_syncchange .text.__rdpq_write8_syncchangeuse)
    *(.text.rdpq_triangle .text.__rdpq_reset_render_mode .text.__rdpq_fixup_mode4 .text.__rdpq_fixup_mode3)
    *libc.a:*-memset.o(.text)    /* memset */
    *libc.a:*-mallocr.o(.text)   /* _malloc_r */
    *libc.a:*-freer.o(.text)     /* _free_r */
    *libc.a:*-malignr.o(.text)   /* _memalign_r */
}

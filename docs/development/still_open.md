# Still open

- **WAV64 menu music with the visualizer on a console.** It works in the emulator, which hides timing problems between the CPU and the RSP. Play a WAV64 for half an hour with the visualizer on, and change playlists and pictures meanwhile.
- **A read error during a WAV64 without Huffman compression stops the menu.** libdragon asserts in `wav64_vadpcm.c` when it reads less than it asked for. `audioconv64` uses Huffman compression unless it is turned off, and the menu stops those songs and tries again later.
- **The music player can't skip inside a WAV64.** `audioconv64` stores no points to continue decoding from.
- **Removing the card during a read stops the picture for up to 5 seconds.** The SC64 waits that long before it gives up, and takes no other command. The menu goes on after that.
- **Pictures can use up the memory.** On a 4 MB console a picture of 640 x 480 leaves about 65 KB. In the emulator, one of several runs stopped there with "Out of memory" from libdragon. With an Expansion Pak it takes a screensaver logo of 1024 x 1024 as well.
- **Smart playlists leave out a ROM that can't be read.** A damaged ROM and an SD error look the same there. An error in a folder does stop the search.

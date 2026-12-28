/**
 * @file ipl3_words.h
 * @brief Words behind the exception vectors that games check, for the exception handlers in assembly
 * @ingroup boot
 */

#ifndef IPL3_WORDS_H__
#define IPL3_WORDS_H__

/*
 * The IPL3 leaves a copy of itself behind the vectors. When a word that a game checks has changed, the game stops
 * or breaks something. An exception handler is placed around these words, and copy_code in cheat_engine.S skips them.
 *
 * 164  Yoshi's Story, Cruis'n World
 * 1BC  Cruis'n World
 * 1D8  Banjo-Kazooie
 * 200  Banjo-Kazooie, Diddy Kong Racing, Kirby 64, 1080 Snowboarding, NBA Courtside
 * 22C  Banjo-Kazooie
 * 234  Cruis'n World
 * 238  Banjo-Kazooie
 * 284  Diddy Kong Racing, NBA Courtside
 * 28C  Cruis'n World
 * 2B8  Yoshi's Story, Cruis'n World
 * 2E8  Perfect Dark, Jet Force Gemini, Mickey's Speedway
 */
#define IPL3_WORDS  0x80000164, 0x800001BC, 0x800001D8, 0x80000200, 0x8000022C, 0x80000234, \
                    0x80000238, 0x80000284, 0x8000028C, 0x800002B8, 0x800002E8

/* Not an instruction, so copy_code can tell it from the code around it */
#define KEPT        0xFFFFFFFF

/* Goes on at one of the words and leaves it out. The code at the label start runs at start_address. */
.macro ipl3_word address, start, start_address
    .org \start + (\address - \start_address), 0xFF     /* what fills a gap is KEPT as well */
    .word KEPT
    .set ipl3_word_\address, 1
.endm

/* Fails if a word between two addresses was not left out */
.macro check_ipl3_words first, end
    .irp address, IPL3_WORDS
        .if (\address >= \first) && (\address < \end)
            .ifndef ipl3_word_\address
                .error "The IPL3 word \address is overwritten"
            .endif
        .endif
    .endr
.endm

#endif // IPL3_WORDS_H__

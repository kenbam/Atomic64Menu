/**
 * @file auto.h
 * @brief Test of the panel without a person, built only with PANEL_AUTO=1. Shared by the menu, the code in the game and panel_auto.py.
 * @ingroup suspend
 *
 * The PC writes a plan into the memory of the SC64 while the console is off. The menu starts the games of the plan. A piece of code
 * in memory that the game leaves alone presses the buttons and writes down what happened, for the PC to read over USB.
 */

#ifndef SUSPEND_AUTO_H__
#define SUSPEND_AUTO_H__

/** @brief In the memory of the console. It has to be free in every game of a plan. The rest up to the end has a pattern that has to stay. */
#define AUTO_RAM_ADDRESS        0x80780000
#define AUTO_RAM_SIZE           0x4000
#define AUTO_RAM_END            0x80790000

/** @brief In the memory of the SC64, between the picture under the panel and the save. */
#define AUTO_PLAN_ADDRESS       0x13FD0000
#define AUTO_STATUS_ADDRESS     0x13FD4000
#define AUTO_NOTES_ADDRESS      0x13FD5000
#define AUTO_NOTES_MAX          400
/** @brief A state_header_t with the registers after a game was put back. */
#define AUTO_REGISTERS_ADDRESS  0x13FDD000
/** @brief Sums of the memory after a game was put back. */
#define AUTO_SUMS_ADDRESS       0x13FDE000
#define AUTO_CART_END           0x13FE0000

/** @brief Behind the largest game that can be tested with pictures, below the state. */
#define AUTO_PICTURES_ADDRESS   0x12800000
#define AUTO_PICTURE_SIZE       0x50000
#define AUTO_PICTURES           10
#define AUTO_MENU_PICTURE_ADDRESS   0x12B20000
#define AUTO_MENU_PICTURE_SIZE  0xA0000
#define AUTO_PICTURES_END       0x12BC0000

#define AUTO_PLAN_MAGIC         0x504C414E      /* PLAN */
#define AUTO_STATUS_MAGIC       0x53544154      /* STAT */
#define AUTO_RAM_MAGIC          0x4155544F      /* AUTO */
#define AUTO_PATTERN            0x5A3C0000      /* and the lower half of the address */
#define AUTO_VERSION            3

/* What a step does. All end after their time. */
#define AUTO_PRESS              0       /* hold the buttons */
#define AUTO_OPEN               1       /* hold R, Z and Start until the panel opens, and choose the row in it */
#define AUTO_WAIT_VALUE         2       /* tap the buttons until a word in the memory of the game has a value */

#define AUTO_CONTINUE           0
#define AUTO_SUSPEND            1
#define AUTO_EXIT               2

/* What happened */
#define AUTO_MENU_STARTED       1       /* a game waits, a failure of the last one */
#define AUTO_MENU_KEPT          2       /* step and error of the view for suspended games */
#define AUTO_MENU_PAGE          3       /* what the page knows of the place, see panel_auto.c */
#define AUTO_MENU_STARTS_GAME   4       /* run, whether it goes on */
#define AUTO_MENU_STUCK         5       /* a message that the plan didn't expect: view */
#define AUTO_MENU_IDLE          6       /* nothing left to start: view */
#define AUTO_REFUSED            10      /* the panel stays shut, because the game saves */
#define AUTO_READS              14      /* the first read of a controller */
#define AUTO_ASKED_PAK          15      /* port from 1, the command. The code presses nothing from here on, except with AUTO_PAKS_ARE_COPIES. */
#define AUTO_NOT_OPENED         16      /* status of the RSP and the RDP, of the interrupts and the PI. The buttons were held long enough. */
#define AUTO_OPENED             11      /* picture, or 0xFFFFFFFF, whether it is empty */
#define AUTO_CLOSED             12      /* whether it could draw, buttons of the real controller */
#define AUTO_CANNOT_LEAVE       13
#define AUTO_SUSPENDS           20      /* tries left */
#define AUTO_SUSPENDED          21      /* whether it failed, how far it got */
#define AUTO_SUSPEND_ENDED      22      /* the game goes on after all, how far it got */
#define AUTO_GOES_ON            23      /* tries left */
#define AUTO_WENT_ON            24      /* picture */
#define AUTO_CANNOT_GO_ON       25      /* how far it got */
#define AUTO_GAVE_UP            26      /* mode. The registers that the guard looks at are in the sums. */

/* Of a run */
#define AUTO_MUST_GO_ON         (1 << 0)    /* the page has to offer the place, or else it must not */
#define AUTO_NEW_SAVE           (1 << 1)    /* delete the save first. Only in AUTO_FOLDER. */
#define AUTO_PAKS_ARE_COPIES    (1 << 2)    /* only in the emulator: the code goes on pressing buttons after the game asked for a pak */
#define AUTO_FOLDER             "/Panel test/"

/** @brief In auto_counts_t.missed: the game asked for a Controller Pak, so the steps ended. */
#define AUTO_MISSED_PAK         (1 << 16)

#define AUTO_STEPS_MAX          200
#define AUTO_RUNS_MAX           8
#define AUTO_PATH_LENGTH        128
/** @brief Sums of 128 KB each, then SCRATCH_ADDRESS and PANEL_ADDRESS. */
#define AUTO_SUM_SIZE           0x20000
#define AUTO_SUMS               66

#ifndef __ASSEMBLER__

#include <stddef.h>
#include <stdint.h>

#define AUTO_SOUND_READS        60

typedef struct {
    uint8_t kind;
    uint8_t choice;             /**< In the panel */
    uint16_t time;              /**< The longest, in 10 ms */
    uint16_t buttons;
    int8_t x, y;
    uint32_t address, mask, value;
} auto_step_t;

typedef struct {
    char path[AUTO_PATH_LENGTH];
    uint32_t flags;
    uint32_t first_step, steps;
} auto_run_t;

typedef struct {
    uint32_t magic, version;
    uint32_t id;                /**< Different in each upload */
    uint32_t runs, steps;
    auto_run_t run[AUTO_RUNS_MAX];
    auto_step_t step[AUTO_STEPS_MAX];
} auto_plan_t;

/** @brief Kept by the code that watches the controller. */
typedef struct {
    uint32_t reads;             /**< Answers of the controller */
    uint32_t no_answers;        /**< No controller */
    uint32_t real_buttons;      /**< Of a person */
    uint32_t pictures;          /**< Times the game showed another one */
    uint32_t silent;            /**< Reads while the sound chip had nothing to play */
    uint32_t missed;            /**< Steps that ended without what they waited for */
} auto_counts_t;

/** @brief How much sound the chip had to play in the last AUTO_SOUND_READS reads of the controller. */
typedef struct {
    uint32_t bytes;             /**< Added up, only what plays */
    uint32_t waiting;           /**< Reads with a second buffer */
    uint32_t longest;           /**< The most that was left of a buffer */
    uint32_t reads;
} auto_sound_t;

typedef struct {
    uint32_t number;            /**< From 1, written last */
    uint32_t what;
    uint32_t ticks;
    uint32_t a, b;
    uint32_t step;
    auto_counts_t counts;
    uint32_t pattern;           /**< Words of the pattern that changed, and of AUTO_RAM_MAGIC */
    uint32_t vi[3];             /**< Control, address and width of the picture */
    auto_sound_t sound;
} auto_note_t;

typedef struct {
    uint32_t magic;
    uint32_t id;
    uint32_t boots;             /**< Of the menu */
    uint32_t run;               /**< The next one */
    uint32_t opened;            /**< Different each time. The highest bit means that the picture was empty. */
    uint32_t notes;
    /** Of the menu, again and again */
    uint32_t alive, view, underruns;
} auto_status_t;

/** @brief At AUTO_RAM_ADDRESS. */
typedef struct {
    uint32_t magic;
    void (*step_entry) (void);
    /** For the panel and state.c. They only change the memory of the SC64, which has to be writable except for note(). */
    uint32_t (*buttons) (uint32_t real_buttons);
    void (*note) (uint32_t what, uint32_t a, uint32_t b, uint32_t writable);
    uint32_t (*picture) (void);
    void (*opened) (void);
    void (*sum_memory) (void);
    void (*sum_rest) (void);

    uint32_t stub_address;      /**< Where the exception handler goes on */
    uint32_t steps, step, elapsed, last_ticks;
    uint32_t opened_before;     /**< Of auto_status_t, when the step began */
    uint32_t knows_opened;
    uint32_t looks, pause;      /**< Again after an empty picture, and the time until then */
    uint32_t noted_reads;
    uint32_t panel_reads, panel_real_buttons;   /**< Since the panel opened */
    uint32_t paks_are_copies;
    uint32_t last_picture;
    uint32_t last_answer;       /**< What the game got */
    auto_counts_t counts;
    uint32_t sound[AUTO_SOUND_READS];       /**< Of each read. The highest bit means that a second buffer waits. */
    auto_step_t list[AUTO_STEPS_MAX];
} auto_ram_t;

_Static_assert(sizeof(auto_note_t) == 80, "auto_note_t");
_Static_assert(AUTO_PLAN_ADDRESS + sizeof(auto_plan_t) <= AUTO_STATUS_ADDRESS, "The plan is too large");
_Static_assert(AUTO_NOTES_ADDRESS + AUTO_NOTES_MAX * sizeof(auto_note_t) <= AUTO_REGISTERS_ADDRESS, "Too many notes");
_Static_assert(AUTO_PICTURES_ADDRESS + AUTO_PICTURES * AUTO_PICTURE_SIZE <= AUTO_MENU_PICTURE_ADDRESS, "Too many pictures");
_Static_assert(AUTO_MENU_PICTURE_ADDRESS + AUTO_MENU_PICTURE_SIZE <= AUTO_PICTURES_END, "The picture of the menu is too large");

#endif // __ASSEMBLER__

#endif // SUSPEND_AUTO_H__

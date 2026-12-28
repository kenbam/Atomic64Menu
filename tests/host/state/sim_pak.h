// Four simulated controllers with paks.
#pragma once
#include <setjmp.h>
#include <stdbool.h>
#include <stdint.h>

#define SIM_BANKS   4
#define BANK        32768

typedef struct {
    int type;               // JOYPAD_ACCESSORY_TYPE_*
    int banks;              // of a Controller Pak
    int bank;               // selected
    bool dead;              // forgets what is written
    bool no_select;         // takes a bank selection for a write to the first block, for one bank
    int switches;           // what the menu believes: 1 for banks to select, -1 for none, 0 to detect the pak again
    uint8_t data[SIM_BANKS * BANK];
} sim_pak_t;

extern sim_pak_t sim[4];
extern int sim_commands;            // blocks read or written so far
extern int sim_writes;

extern int sim_bad_every;           // every nth command fails, 0 for never
extern int sim_action_at;           // calls sim_action after this many more commands, -1 for never
extern void (*sim_action) (void);
extern bool sim_reset_pressed;
extern void (*sim_log) (int port, uint16_t address, bool write);   // called for each command, or NULL

// The console loses power at this many more block writes or renames, -1 for never. Half of the block gets written.
extern int sim_cut_after;
extern jmp_buf sim_power_cut;

void sim_reset (void);
void sim_restart (void);                    // the menu starts again, and the paks keep their selected banks
void sim_insert (int port, int banks);      // random contents

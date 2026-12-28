/**
 * @file rcp_state.h
 * @brief Registers of the graphics, sound and interface chips for a state
 * @ingroup suspend
 */

#ifndef SUSPEND_RCP_STATE_H__
#define SUSPEND_RCP_STATE_H__

#include "state_format.h"

/**
 * @brief Fill in the registers. Only while the chips are idle.
 *
 * @param sound_speed From sound_speed_measure(), or 0.
 */
void rcp_save(state_header_t *header, uint32_t sound_speed);

/** @brief Bring the chips to where they were. The memory of the console and of the RSP has to be there already. */
void rcp_load(const state_header_t *header);

#endif // SUSPEND_RCP_STATE_H__

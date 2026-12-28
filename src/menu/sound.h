/**
 * @file sound.h
 * @brief Menu Sound
 * @ingroup menu
 */

#ifndef SOUND_H__
#define SOUND_H__

#include <stdbool.h>
#include <stdint.h>

#define SOUND_MP3_PLAYER_CHANNEL    (0) /**< Mixer channel (and the next one) for music */


/**
 * @brief Enumeration of available sound effects for menu interactions.
 * 
 * This enumeration defines the different sound effects that can be used
 * for menu interactions.
 */
typedef enum {
    SFX_CURSOR,  /**< Sound effect for cursor movement */
    SFX_ERROR,   /**< Sound effect for error */
    SFX_ENTER,   /**< Sound effect for entering a menu */
    SFX_EXIT,    /**< Sound effect for exiting a menu */
    SFX_SETTING, /**< Sound effect for changing a setting */
    SFX_INSERT,  /**< A cartridge goes into the slot */
    SFX_PICKUP,  /**< A game is picked up to look at it */
} sound_effect_t;

typedef struct {
    float peak_l;
    float peak_r;
    float avg_l;
    float avg_r;
    bool valid;
} sound_bgm_meter_t;

/**
 * @brief Initialize the sound system and load the sound effects.
 */
void sound_init(void);

/**
 * @brief Use other sound effects, or NULL for the normal ones.
 *
 * @param set Beginning of the names of the files, up to the "_". The normal ones are used in place of missing files.
 */
void sound_use_effects (const char *set);

/**
 * @brief Enable or disable sound effects.
 * 
 * @param enable True to enable sound effects, false to disable.
 */
void sound_use_sfx(bool enable);

/**
 * @brief Play a specified sound effect.
 * 
 * @param sfx The sound effect to play, as defined in sound_effect_t.
 */
void sound_play_effect(sound_effect_t sfx);

/**
 * @brief Deinitialize the sound system.
 * 
 * This function deinitializes the sound system, releasing any resources
 * that were allocated.
 */
void sound_deinit(void);

/**
 * @brief Mix music ahead of time. Call it once per frame and while waiting for the next one.
 */
void sound_poll(void);

/** @brief Whether less than half of the music that can be mixed ahead is there. */
bool sound_is_low(void);

/** @brief The same a little earlier. When it is low, sound_poll() may decode two pieces of a song in one frame. */
bool sound_is_almost_low(void);

/**
 * @brief Keep the music going inside a long operation, without slowing it down more than needed.
 *
 * After sound_music_fade_out() it stays silent until the next sound_poll().
 */
void sound_poll_if_low(void);

/** @brief Whether a song plays and less than half of the music that can be mixed ahead is there. */
bool sound_music_needs_time(void);

/**
 * @brief Whether a job that can wait may do its next step on the card now. Ask once per poll before every step that
 * writes, or that blocks for longer than a read. With a slow card, a few of them in a row stop the music.
 *
 * @param waited Counts the polls without a step. Keep it with the job, 0 at the start.
 */
bool sound_allows_card_work(int *waited);

/** @brief Whether the file of the music could not be read since the last call. libdragon goes on with noise then. */
bool sound_music_take_failure(void);

/**
 * @brief Drop the music that was mixed but not heard yet.
 */
void sound_music_flush(void);

/**
 * @brief Fade out what was mixed but not heard yet. Call it when music stops or changes.
 */
void sound_music_fade_out(void);

/**
 * @brief Pause or resume the music without losing its position.
 *
 * @param hold True to pause, false to resume.
 */
void sound_music_hold(bool hold);

/** @brief Number of times the music ran dry since boot. */
uint32_t sound_get_underruns(void);

/**
 * @brief Measure the music that is being heard now.
 *
 * @param meter Output levels, normalized to 0.0 to 1.0.
 * @return true if music is playing and the meter is enabled.
 */
bool sound_bgm_meter_get(sound_bgm_meter_t *meter);
void sound_bgm_meter_enable(bool enabled);

#endif /* SOUND_H__ */

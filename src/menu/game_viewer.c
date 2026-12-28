/**
 * @file game_viewer.c
 * @brief Shows the box and the cartridge or disk of the open game on the whole screen, to turn it with the stick
 * @ingroup menu
 */

#include <malloc.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "canvas.h"
#include "close_view.h"
#include "facts.h"
#include "game_viewer.h"
#include "look.h"
#include "remote.h"
#include "sound.h"
#include "ui_components/constants.h"
#include "utils/memory.h"
#include "utils/utils.h"

#define OPEN_SECONDS    (0.28f)
#define SWAP_SECONDS    (0.40f)
#define TURN_SPEED      (3.6f)      // Radians per second with the stick at its end
#define STICK_MAX       (75.0f)
#define STICK_DEAD      (8)
#define PITCH_MAX       (1.35f)
#define CAMERA_DOWN     (0.13f)
#define CENTER_Y        (196.0f)
#define FLOOR_Y         (-0.74f)
#define HORIZON         (312)
#define TEXT_X          (VISIBLE_AREA_X0 + TEXT_MARGIN_HORIZONTAL)
#define TEXT_Y          (LAYOUT_ACTIONS_SEPARATOR_Y + BORDER_THICKNESS + TEXT_MARGIN_VERTICAL)
#define FACT_Y          (394)       // The last line
#define FACT_CHARS      (108)       // Two lines
#define FACT_LINE       (60)
#define LINE_HEIGHT     (19)
#define RECORD_BYTES    (KiB(115))  // A scene takes up to 82 KB, and one more piece fits
#define PIECE_BYTES     (KiB(33))   // The largest piece of a block, with what malloc adds
#define BACKGROUNDS     (4)
#define BACKGROUND_LINES (480)      // With 4 pixels in each, they fit into the memory for textures
#define BACKGROUND_STRIDE (8)
#define HINTS_BYTES     (KiB(32))
#define TEXT_WIDTH      (VISIBLE_AREA_WIDTH - (TEXT_MARGIN_HORIZONTAL * 2))
#define HINTS_SECONDS   (3.0f)      // They cover a part of the side
#define HINTS_Y         (LAYOUT_ACTIONS_SEPARATOR_Y + 14)

static game_model_t *model = NULL;
static game_model_kind_t kind;
static pose_t pose;
static component_rect_t start;
static float opened;                // From 0 to 1
static float swapping;              // From 0 to 1 while the box becomes the cartridge or back
static float yaw, pitch, yaw_speed, pitch_speed;
static float idle_time;             // For a slow sway, so that the light moves over it
static float camera_down;           // In the last frame. A close side is looked at straight.
static uint32_t last_frame;
static const char *facts = NULL;
static unsigned int facts_turn;
static rdpq_paragraph_t *fact = NULL;
static rspq_block_t *recorded = NULL;       // The scene of the last frame
static uint8_t *backgrounds = NULL;
static surface_t background;        // One of them
static int background_number;
static color_t background_color;
static color_t floor_far, floor_near;      // The lower part of the background, black without one
static rspq_block_t *hints = NULL;          // Drawn again until they change
static char hints_keys[96];
static bool shows_back;
static bool stick_was_centered[JOYPAD_PORT_COUNT];     // Since it opened. A stick that is stuck must not turn the box.
static float hints_left;            // How long the controls stay, in seconds, while it is close

static void free_block (void *block) {
    rspq_block_free(block);
}

static void forget_block (rspq_block_t **block) {
    if (*block) {
        // It has memory of the RDP too, which may still read it
        canvas_leave_block();
        rdpq_call_deferred(free_block, *block);
        *block = NULL;
    }
}

static void forget_blocks (void) {
    forget_block(&recorded);
    if (backgrounds) {
        rdpq_call_deferred(free, backgrounds);
        backgrounds = NULL;
    }
    forget_block(&hints);
}

static void free_fact (void *paragraph) {
    rdpq_paragraph_free(paragraph);
}

static void forget_fact (void) {
    if (fact) {
        rdpq_call_deferred(free_fact, fact);    // The last frame may still draw it
        fact = NULL;
    }
}


void game_viewer_open (menu_t *menu, game_model_t *new_model, component_rect_t from) {
    game_viewer_close();
    model = new_model;
    kind = !model || game_model_has_box_art(model) ? GAME_MODEL_BOX : game_model_get_content(model);
    start = from;
    opened = 0.0f;
    swapping = 1.0f;
    yaw = pitch = yaw_speed = pitch_speed = 0.0f;
    idle_time = 0.0f;
    last_frame = TICKS_READ();
    shows_back = false;
    memset(stick_was_centered, 0, sizeof(stick_was_centered));
    if (model) {
        close_view_open(menu, model);
    }
}

void game_viewer_close (void) {
    close_view_close();
    bool made_room = game_model_take_made_room(model);
    game_model_free(model);
    model = NULL;
    facts = NULL;
    forget_blocks();
    forget_fact();
    if (made_room && look_has_made_room()) {
        rspq_wait();    // The background of the look needs the memory of the box
        look_made_room();
    }
}

void game_viewer_set_facts (const char *text, unsigned int turn) {
    facts = text;
    facts_turn = turn;
}

/** Another one each time the box is turned around. */
static void update_fact (void) {
    float facing = pose.rotation[2][2];
    bool back = kind == GAME_MODEL_BOX && !close_view_is_wanted() && facing < (shows_back ? 0.0f : -0.35f);
    if (!facts || back == shows_back) {
        return;
    }
    shows_back = back;
    char text[FACT_LENGTH];
    forget_fact();
    if (back && facts_pick(facts, facts_turn++, 60.0f, FACT_CHARS, NULL, text)) {
        facts_break_lines(text, FACT_LINE);
        char *escaped = ui_components_text_escape(text);
        const char *shown = escaped ? escaped : text;
        fact = fonts_build(&(rdpq_textparms_t) {
            .style_id = STL_DEFAULT, .width = TEXT_WIDTH, .height = 80, .align = ALIGN_CENTER, .wrap = WRAP_WORD,
        }, shown, strlen(shown));
        free(escaped);
    }
}

bool game_viewer_is_open (void) {
    return model != NULL;
}

bool game_viewer_make_room (void) {
    bool made_room = close_view_free_scans();
    return game_model_take_made_room(model) || made_room;
}

game_model_t *game_viewer_take_model (game_model_kind_t *model_kind, pose_t *model_pose, float *down) {
    game_model_t *taken = model;
    *down = camera_down;
    *model_kind = kind;
    *model_pose = pose;
    model = NULL;
    forget_blocks();
    close_view_close();
    return taken;
}

static float clamp (float value, float low, float high) {
    return fminf(high, fmaxf(low, value));
}

/** The stick, or the d-pad and the C buttons, from -1 to 1. The d-pad turns to the next side while it is close. */
static void read_direction (float *x, float *y, bool is_close) {
    *x = *y = 0.0f;
    JOYPAD_PORT_FOREACH (port) {
        joypad_inputs_t inputs = joypad_get_inputs(port);
        joypad_buttons_t buttons = remote_get_buttons(port);
        bool is_out = abs(inputs.stick_x) > STICK_DEAD || abs(inputs.stick_y) > STICK_DEAD;
        stick_was_centered[port] |= !is_out;
        if (is_out && stick_was_centered[port]) {
            *x += inputs.stick_x / STICK_MAX;
            *y += inputs.stick_y / STICK_MAX;
        }
        *x += ((buttons.d_right && !is_close) || buttons.c_right) - ((buttons.d_left && !is_close) || buttons.c_left);
        *y += (buttons.d_up || buttons.c_up) - (buttons.d_down || buttons.c_down);
    }
    *x = clamp(*x, -1.0f, 1.0f);
    *y = clamp(*y, -1.0f, 1.0f);
}

static void turn_to_next_side (int direction) {
    if (close_view_turn(direction)) {
        sound_play_effect(SFX_CURSOR);
    }
}

static void update_turn (float seconds, float x, float y) {
    // It follows the stick at once, and rolls on for a moment when it is released.
    float grip = 1.0f - expf(-seconds * (x != 0.0f || y != 0.0f ? 14.0f : 3.0f));
    yaw_speed += ((x * TURN_SPEED) - yaw_speed) * grip;
    pitch_speed += ((-y * TURN_SPEED * 0.8f) - pitch_speed) * grip;
    yaw += yaw_speed * seconds;
    pitch = clamp(pitch + (pitch_speed * seconds), -PITCH_MAX, PITCH_MAX);
}

static void update (float seconds) {
    float x, y;
    bool is_close = close_view_is_wanted();
    read_direction(&x, &y, is_close);
    if (close_view_update(seconds, is_close ? x : 0.0f, is_close ? y : 0.0f)) {
        turn_to_next_side(x > 0.0f ? 1 : -1);
    }
    if (is_close) {
        close_view_get_turn(&yaw, &pitch);
        yaw_speed = pitch_speed = 0.0f;
    } else {
        update_turn(seconds, x, y);
    }
    hints_left = fmaxf(0.0f, hints_left - seconds);
    idle_time += seconds;
    opened = fminf(1.0f, opened + (seconds / OPEN_SECONDS));
    float before = swapping;
    swapping = fminf(1.0f, swapping + (seconds / SWAP_SECONDS));
    if (before < 0.5f && swapping >= 0.5f) {
        kind = kind == GAME_MODEL_BOX ? game_model_get_content(model) : GAME_MODEL_BOX;
    }
}

static pose_t get_pose (void) {
    float left = 1.0f - opened;
    left = left * left * left;
    float width, height;
    game_model_get_box_size(model, &width, &height);
    vec3_t from = scene3d_from_screen(start.x + (start.width / 2), start.y + (start.height / 2));
    float from_scale = start.width > 0 ? start.width / (width * 240.0f) : 0.1f;
    float bump = sinf(swapping * (float)M_PI);
    // Edge on in the middle of the turn, where the change is not visible
    float turn = swapping < 0.5f ? swapping * (float)M_PI : (swapping - 1.0f) * (float)M_PI;
    // Turned a little, so that it looks solid right away
    float sway = 0.09f * sinf(idle_time * 0.9f);
    return scene3d_pose(yaw + turn - ((0.42f + sway) * (1.0f - left)), pitch + (0.10f * (1.0f - left)), 0.0f,
        (vec3_t) { from.x * left, (from.y * left) + (0.06f * bump), from.z * left }, from_scale + ((1.0f - from_scale) * (1.0f - left)));
}

/** On a dark band, because the box can come close and be bright. */
static void draw_fact (void) {
    int y = FACT_Y - ((fact->nlines - 1) * LINE_HEIGHT);
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
    rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
    rdpq_set_prim_color(RGBA32(0, 0, 0, 0xA0));
    rdpq_fill_rectangle(0, y - 8, display_get_width(), FACT_Y + LINE_HEIGHT + 7);
    canvas_paragraph(fact, TEXT_X, y, false);
}

/** Over the side, on black. */
static void draw_close_hints (void) {
    rdpq_set_mode_fill(RGBA32(0x00, 0x00, 0x00, 0xFF));
    rdpq_fill_rectangle(0, HINTS_Y, display_get_width(), display_get_height());
    if (look_is_active()) {
        look_draw_keys(hints_keys, TEXT_X, HINTS_Y + 12, TEXT_WIDTH, false);
    } else {
        canvas_line(STL_DEFAULT, ALIGN_CENTER, TEXT_X, HINTS_Y + 12, TEXT_WIDTH, hints_keys, NULL);
    }
}

static bool shows_close_hints (void) {
    return close_view_is_wanted() && hints_left > 0.0f;
}

/** The text takes 2 ms of the CPU. */
static void record_hints (void) {
    if (!shows_close_hints()) {
        forget_block(&hints);
        return;
    }
    char keys[sizeof(hints_keys)];
    bool has_closer = close_view_has_closer(), can_move = close_view_can_move();
    snprintf(keys, sizeof(keys), "%s%s%s%sB: Back", can_move ? "A: Read on | " : "", has_closer ? "R: Closer | " : "",
        can_move && !has_closer ? "Stick: Move | " : "", close_view_has_sides() ? "◀ ▶: Turn | " : "");
    if (strcmp(keys, hints_keys) != 0) {
        forget_block(&hints);
        strcpy(hints_keys, keys);
    }
    if (!hints && memory_is_free_in_pieces(HINTS_BYTES, PIECE_BYTES)) {
        rspq_block_begin();
        draw_close_hints();
        hints = rspq_block_end();
    }
}

static void draw_box_hints (const char *message) {
    char actions[40];
    snprintf(actions, sizeof(actions), "R: Closer | Z: %s",
        kind != GAME_MODEL_BOX ? "Box" : game_model_get_content(model) == GAME_MODEL_DISK ? "Disk" : "Cartridge");
    if (look_is_active()) {
        // The controls of a look need canvas_show()
        canvas_line(STL_YELLOW, ALIGN_CENTER, TEXT_X, TEXT_Y, TEXT_WIDTH, message ? message : "", NULL);
        char keys[64];
        snprintf(keys, sizeof(keys), "A: Play | %s | B: Back", actions);
        look_draw_keys(keys, TEXT_X, TEXT_Y + 20, TEXT_WIDTH, false);
    } else {
        if (message) {
            ui_components_actions_bar_text_draw(STL_YELLOW, ALIGN_CENTER, VALIGN_TOP, "%s", message);
        }
        ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP, "\nA: Play | B: Back");
        ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_RIGHT, VALIGN_TOP, "\nStick: Turn | %s", actions);
    }
}

static color_t get_background_color (void) {
    color_t c = game_model_get_color(model);
    float light = 1.0f - (0.6f * close_view_get_amount());      // Next to a side that is read
    return RGBA32((int)(c.r * light), (int)(c.g * light), (int)(c.b * light), 0xFF);
}

/** Its many lines would take 5 ms of the CPU and 2 ms of the RDP, so they are drawn as an image that is only 4 pixels wide. */
static void prepare_background (void) {
    color_t c = get_background_color();
    int height = display_get_height();
    if (!backgrounds && height <= BACKGROUND_LINES) {
        backgrounds = memalign(16, BACKGROUNDS * BACKGROUND_LINES * BACKGROUND_STRIDE);
        background_color.a = 0;     // Not this one yet
    }
    if (!backgrounds || memcmp(&c, &background_color, sizeof(c)) == 0) {
        return;
    }
    background_color = c;
    background_number = (background_number + 1) % BACKGROUNDS;      // The last frames may still use the others
    background = surface_make(backgrounds + (background_number * BACKGROUND_LINES * BACKGROUND_STRIDE), FMT_RGBA16, BACKGROUND_STRIDE / 2, height, BACKGROUND_STRIDE);
    #define SHADE(amount) RGBA32((int)(c.r * (amount)), (int)(c.g * (amount)), (int)(c.b * (amount)), 0xFF)
    scene3d_gradient_to_image(&background, 0, HORIZON, SHADE(0.04f), SHADE(0.42f));
    floor_far = SHADE(0.20f);
    floor_near = SHADE(0.03f);
    scene3d_gradient_to_image(&background, HORIZON, height, floor_far, floor_near);
    #undef SHADE
    data_cache_hit_writeback(background.buffer, height * BACKGROUND_STRIDE);
}

static void draw_background_part (int x0, int y0, int x1, int y1) {
    if (x0 < x1 && y0 < y1) {
        rdpq_texture_rectangle(TILE0, x0, y0, x1, y1, x0 % (BACKGROUND_STRIDE / 2), y0);
    }
}

static void draw_background (void) {
    int width = display_get_width(), height = display_get_height();
    if (!backgrounds) {
        rdpq_set_mode_fill(RGBA32(0, 0, 0, 0xFF));
        rdpq_fill_rectangle(0, 0, width, height);
        return;
    }
    area_t hole;
    if (!game_model_get_covered(model, kind, &pose, &hole)) {
        hole = (area_t) { width, 0, width, height };
    }
    rdpq_set_mode_copy(false);
    rdpq_tex_upload(TILE0, &background, &(rdpq_texparms_t) { .s.repeats = REPEAT_INFINITE });
    rdpq_set_tile_size(TILE0, 0, 0, width, height);     // It repeats, and RDP_CHECK takes that for a mistake
    draw_background_part(0, 0, hole.x0, height);
    draw_background_part(hole.x1, 0, width, height);
    draw_background_part(hole.x0, 0, hole.x1, hole.y0);
    draw_background_part(hole.x0, hole.y1, hole.x1, height);
    rdpq_sync_pipe();
}

static void draw_scene (bool only_side) {
    float close = close_view_get_amount();
    draw_background();

    if (!only_side) {
        game_model_set_reading_light(close);
        game_model_set_label_covered(close_view_covers_label());
        if (opened > 0.6f && close < 0.9f) {
            scene3d_mirror_begin(FLOOR_Y, HORIZON, floor_far, floor_near);
            game_model_draw(model, kind, &pose);
            scene3d_mirror_end();
        }
        game_model_draw(model, kind, &pose);
        game_model_set_reading_light(0.0f);
        game_model_set_label_covered(false);
    }
    close_view_draw();
}

static void draw_all (bool only_side, const char *message) {
    draw_scene(only_side);
    if (fact && !message) {
        draw_fact();
    }
    if (!close_view_is_wanted()) {
        draw_box_hints(message);
    } else if (hints) {
        rspq_block_run(hints);
    } else if (shows_close_hints()) {
        draw_close_hints();
    }
}

/** Whether the last frame can be used again. That is when a side or the cartridge is close, and nothing moves. */
static bool can_draw_again (bool only_side, const char *message) {
    static struct {
        pose_t pose;
        const void *label, *fact;
        int only_side, has_hints, covers_label;
    } last, now;
    now = (typeof(now)) { pose, game_model_get_label_image(model), fact, only_side, hints_left > 0.0f, close_view_covers_label() };
    bool same = memcmp(&now, &last, sizeof(now)) == 0;
    last = now;
    return close_view_is_same() && same && recorded && !message && close_view_is_wanted() && (only_side || kind == GAME_MODEL_CARTRIDGE);
}

static void draw (surface_t *display, const char *message) {
    rdpq_attach(display, NULL);
    bool only_side = close_view_begin();
    static int images_freed = 0;
    if (images_freed != look_get_images_freed()) {
        images_freed = look_get_images_freed();
        forget_block(&recorded);
        forget_block(&hints);
    }
    if (can_draw_again(only_side, message)) {
        close_view_draw_again();
        rspq_block_run(recorded);
    } else {
        forget_block(&recorded);
        prepare_background();
        record_hints();
        if (memory_is_free_in_pieces(RECORD_BYTES, PIECE_BYTES)) {
            // The queue is short. Without this the CPU waits for the RDP, and then the RDP for the next frame of the CPU.
            rspq_block_begin();
            draw_all(only_side, message);
            recorded = rspq_block_end();
            remote_end_step("record");
            rspq_block_run(recorded);
        } else {
            draw_all(only_side, message);
        }
    }
    rdpq_detach_show();
}

/** The same as in a manual: R larger, L smaller, A reads on, and B shows everything first. Returns true when the game is to start. */
static bool process (menu_t *menu, bool can_go_close) {
    bool is_close = close_view_is_wanted();
    int steps = menu->actions.options - menu->actions.lz_context;
    if (menu->actions.look && opened >= 1.0f && swapping >= 1.0f && !is_close && close_view_get_amount() == 0.0f) {
        swapping = 0.0f;
        sound_play_effect(SFX_SETTING);
    } else if (steps != 0 && swapping >= 1.0f && can_go_close) {
        if (close_view_move(steps, kind, &pose)) {
            sound_play_effect(SFX_SETTING);
        }
        hints_left = HINTS_SECONDS;     // Also if it can't go closer
    } else if (menu->actions.back) {
        sound_play_effect(SFX_EXIT);
        if (is_close) {
            close_view_leave();
        } else {
            game_viewer_close();
        }
    } else if (is_close && menu->actions.settings) {
        hints_left = hints_left > 0.0f ? 0.0f : HINTS_SECONDS;
        sound_play_effect(SFX_SETTING);
    } else if (is_close && menu->actions.enter) {
        if (close_view_read_on()) {
            sound_play_effect(SFX_CURSOR);
        }
    } else if (is_close) {
        JOYPAD_PORT_FOREACH (port) {
            joypad_buttons_t pressed = remote_get_buttons_pressed(port);
            if (pressed.d_left || pressed.d_right) {
                turn_to_next_side(pressed.d_right ? 1 : -1);
            }
        }
    }
    return !is_close && menu->actions.enter;
}

void game_viewer_poll (void) {
    if (model) {
        close_view_poll();
    }
}

bool game_viewer_display (menu_t *menu, surface_t *display, const char *message) {
    uint32_t now = TICKS_READ();
    float seconds = fminf(0.1f, TICKS_TO_US(now - last_frame) / 1000000.0f);
    last_frame = now;

    remote_in_view(close_view_is_wanted() ? "3D_CLOSE" : "3D");

    // Nothing else while the game is about to start
    bool starts = process(menu, !message);
    if (!model) {
        return false;
    }
    game_model_prepare(model);      // Can replace a picture, so before anything asks for one
    update(seconds);
    float close = close_view_get_amount();
    camera_down = CAMERA_DOWN * (1.0f - close);
    scene3d_set_camera(camera_down, display_get_width() / 2, CENTER_Y + (((display_get_height() / 2) - CENTER_Y) * close));
    pose_t whole_box = get_pose();
    pose = close_view_get_pose(&whole_box);
    update_fact();
    draw(display, message);
    return starts;
}

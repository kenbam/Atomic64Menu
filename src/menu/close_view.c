/**
 * @file close_view.c
 * @brief Holds the box or the cartridge of the 3D view so close that its text can be read
 * @ingroup menu
 */

#include <math.h>
#include <string.h>

#include "block_image.h"
#include "box_scans.h"
#include "close_view.h"
#include "look.h"
#include "manual_cache.h"
#include "manual_file.h"
#include "ui_components/constants.h"
#include "utils/utils.h"

#define COME_SECONDS    (0.30f)
#define TURN_SECONDS    (0.36f)
#define ZOOM_SPEED      (16.0f)     // Of the difference per second
#define MOVE_SPEED      (620.0f)    // Pixels of the screen per second with the stick at its end
#define READ_STEP       (0.85f)     // Of the screen, so that some lines stay on it
#define READ_REST       (0.12f)     // Less than this isn't worth a step
#define LARGE           (1.5f)      // Pixels of the screen for one of the scan at the closest step, as for manuals
#define SHRINK_MIN      (0.65f)     // A large scan that is smaller on the screen takes longer than a frame
#define STEP_FACTOR     (1.35f)     // Steps that are closer to each other are left out
#define STEPS_MAX       (4)
#define FLICK           (0.7f)      // Of the way of the stick

static menu_t *menu;
static game_model_t *model = NULL;
static game_model_kind_t kind;
static game_model_place_t place, next_place;    // The other one is on its way while they are different
static game_model_side_t side;
static int step;                    // 0 for the whole box. The player chose it, but a side without a scan has only the first one.
static float amount;                // From 0 for the whole box to 1 for close to it
static float turned;                // From 0 to 1, on the way to next_place
static pose_t turned_from;
static float width;                 // Of the side on the screen
static float center_x, center_y;    // The point of the side in the middle of the screen, from 0 to 1
static float goal_x, goal_y;
static bool stick_is_out;
static bool has_scans, asked_for_scans;
static bool looks_for_scans, owes_room;     // The room of the last scans goes to the next ones, or back to the look
static game_model_kind_t scans_kind;
static manual_cache_state_t cache_state;
static bool is_drawn, is_large, is_complete, is_covered;     // In this frame: the side, its large scan, all lines of the scan that belong there, and all lines of any scan

void close_view_open (menu_t *new_menu, game_model_t *new_model) {
    close_view_close();
    menu = new_menu;
    model = new_model;
}

bool close_view_free_scans (void) {
    bool made_room = (owes_room || (has_scans && look_has_made_room())) && !game_model_has_made_room(model);
    if (looks_for_scans) {
        box_scans_cancel();
    }
    if (has_scans) {
        manual_cache_clear();
        manual_file_close();
    }
    has_scans = asked_for_scans = looks_for_scans = owes_room = false;
    return made_room;
}

void close_view_close (void) {
    if (close_view_free_scans()) {
        look_made_room();
    }
    model = NULL;
    step = 0;
    amount = 0.0f;
    turned = 1.0f;
}

static void give_room_back (void) {
    if (owes_room && !game_model_has_made_room(model)) {
        look_made_room();
    }
    owes_room = false;
}

/** Only when somebody wants to be close, because most don't, and it reads the card. */
static void find_scans (void) {
    bool has_front;
    if (asked_for_scans && scans_kind == kind) {
        return;
    }
    owes_room = close_view_free_scans();
    const char *directory = kind == GAME_MODEL_BOX ? game_model_get_scans(model, &has_front) : game_model_get_label(model);
    if (directory) {
        looks_for_scans = box_scans_open(menu->storage_prefix, kind == GAME_MODEL_BOX ? BOX_SCANS_BOX : BOX_SCANS_LABEL, directory);
    }
    asked_for_scans = true;
    scans_kind = kind;
    if (!looks_for_scans) {
        give_room_back();
    }
}

static void open_scans (void) {
    box_scans_state_t state = box_scans_poll();
    if (state == BOX_SCANS_GOES_ON) {
        return;
    }
    looks_for_scans = false;
    has_scans = state == BOX_SCANS_OPEN;
    cache_state = MANUAL_CACHE_OK;
    if (!has_scans) {
        give_room_back();
    }
    owes_room = false;
}

/** Returns -1 if there is no scan of this side. */
static int get_sheet (game_model_place_t of) {
    bool has_front;
    if (!has_scans || kind == GAME_MODEL_DISK) {
        return -1;
    }
    if (kind == GAME_MODEL_CARTRIDGE) {
        return 0;
    }
    game_model_get_scans(model, &has_front);
    return of == GAME_MODEL_BACK ? BOX_SCANS_BACK : of == GAME_MODEL_FRONT && has_front && manual_file_count() > BOX_SCANS_FRONT ? BOX_SCANS_FRONT : -1;
}

/** Then the whole object fits on every TV. */
static float get_whole_width (const game_model_side_t *of) {
    return fminf(VISIBLE_AREA_WIDTH * of->width / of->whole_width, VISIBLE_AREA_HEIGHT * of->width / of->whole_height);
}

/** How wide the side is at each step, from 1 on. Returns the number of steps. A scan limits them, so that nothing gets blurred. */
static int get_steps (float widths[STEPS_MAX]) {
    int count = 0, sheet = get_sheet(place);
    widths[++count] = get_whole_width(&side);
    if (sheet >= 0) {
        float scan = manual_file_get(sheet, MANUAL_PAGE)->width;
        for (float scale = 1.0f; scale <= LARGE; scale += LARGE - 1.0f) {
            if (scan * scale >= widths[count] * STEP_FACTOR) {
                widths[count + 1] = scan * scale;
                count++;
            }
        }
    }
    return count;
}

/** What there is of the step on this side. */
static int get_shown_step (void) {
    float widths[STEPS_MAX];
    return MIN(step, get_steps(widths));
}

static float get_height (void) {
    return width * side.height / side.width;
}

/** How far the middle of the screen can be from the edge of the side. The border is a part of the size. */
static float limit (float center, float size, float visible, float border) {
    float half = (visible / 2 / size) + border;
    return half >= 0.5f ? 0.5f : fminf(1.0f - half, fmaxf(half, center));
}

static float limit_x (float center, float across) {
    return limit(center, across, VISIBLE_AREA_WIDTH, side.border_x / side.width);
}

static float limit_y (float center, float down) {
    return limit(center, down, VISIBLE_AREA_HEIGHT, side.border_y / side.height);
}

bool close_view_is_wanted (void) {
    return step > 0;
}

float close_view_get_amount (void) {
    return amount * amount * (3.0f - (2.0f * amount));
}

static bool find_nearest_side (const pose_t *pose) {
    float best = -2.0f;
    for (game_model_place_t i = 0; i < GAME_MODEL_SIDES; i++) {
        game_model_side_t other;
        if (game_model_get_side(model, kind, i, &other)) {
            const float *m = pose->rotation[2];
            float facing = (m[0] * other.normal.x) + (m[1] * other.normal.y) + (m[2] * other.normal.z);
            if (facing > best) {
                best = facing;
                place = next_place = i;
                side = other;
            }
        }
    }
    return best > -2.0f;
}

bool close_view_move (int steps, game_model_kind_t new_kind, const pose_t *pose) {
    float widths[STEPS_MAX];
    if (turned < 1.0f || (step == 0 && steps < 0)) {
        return false;
    }
    if (step == 0) {
        kind = new_kind;
        find_scans();
        if (!find_nearest_side(pose)) {
            return false;
        }
        width = get_whole_width(&side);
        center_x = center_y = goal_x = goal_y = 0.5f;
        step = 1;
        return true;
    }
    int shown = get_shown_step(), next = shown + steps;
    if (next > get_steps(widths)) {
        return false;
    }
    if (shown == 1 && next > 1) {
        goal_x = goal_y = 0.0f;     // Where one starts to read
    }
    step = next;
    return true;
}

void close_view_leave (void) {
    step = 0;
}

static bool find_next_side (int direction, game_model_place_t *found) {
    game_model_side_t other;
    for (int i = 1; i < GAME_MODEL_SIDES; i++) {
        game_model_place_t next = (place + (direction * i) + GAME_MODEL_SIDES) % GAME_MODEL_SIDES;
        if (game_model_get_side(model, kind, next, &other)) {
            *found = next;
            return true;
        }
    }
    return false;
}

bool close_view_turn (int direction) {
    return step > 0 && turned >= 1.0f && next_place == place && find_next_side(direction, &next_place);
}

bool close_view_read_on (void) {
    float widths[STEPS_MAX];
    if (step == 0 || turned < 1.0f || next_place != place) {
        return false;
    }
    if (close_view_can_move()) {
        get_steps(widths);
        float across = widths[get_shown_step()], down = across * side.height / side.width;
        float right = limit_x(1.0f, across), bottom = limit_y(1.0f, down);
        float x = limit_x(goal_x, across), y = limit_y(goal_y, down);
        if ((bottom - y) * down > VISIBLE_AREA_HEIGHT * READ_REST) {
            goal_x = x;
            goal_y = y + (VISIBLE_AREA_HEIGHT * READ_STEP / down);
            return true;
        }
        if ((right - x) * across > VISIBLE_AREA_WIDTH * READ_REST) {
            goal_x = x + (VISIBLE_AREA_WIDTH * READ_STEP / across);
            goal_y = 0.0f;
            return true;
        }
    }
    return close_view_turn(1);
}

/** Where the side is on the screen, on whole pixels so that it doesn't flicker. */
static void get_corner (float *left, float *top) {
    *left = roundf((DISPLAY_WIDTH / 2) - (center_x * width));
    *top = roundf((DISPLAY_HEIGHT / 2) - (center_y * get_height()));
}

/** Straight in front of the camera, with the side where it is flat. */
static pose_t get_straight_pose (void) {
    float left, top;
    get_corner(&left, &top);
    pose_t pose = { .scale = scene3d_get_scale(width) / side.width };
    pose.position = (vec3_t) {
        scene3d_get_scale(left + ((width - DISPLAY_WIDTH) / 2)), -scene3d_get_scale(top + ((get_height() - DISPLAY_HEIGHT) / 2)) - (side.up * pose.scale), -side.distance * pose.scale,
    };
    scene3d_face(&pose, side.right, side.down, side.normal);
    return pose;
}

static float length_of (vec3_t v) {
    return sqrtf((v.x * v.x) + (v.y * v.y) + (v.z * v.z));
}

/** What a rotation by this angle leaves as it is, with a length of 1. */
static vec3_t find_axis (const float m[3][3], float angle) {
    vec3_t axis = { m[2][1] - m[1][2], m[0][2] - m[2][0], m[1][0] - m[0][1] };
    if (angle > 2.0f) {
        // At half a turn, these differences are 0. The longest column of the rest is safe.
        vec3_t sign = axis;
        float c = cosf(angle);
        int i = m[0][0] > m[1][1] ? (m[0][0] > m[2][2] ? 0 : 2) : (m[1][1] > m[2][2] ? 1 : 2);
        float column[3] = { m[0][i] + m[i][0], m[1][i] + m[i][1], m[2][i] + m[i][2] };
        column[i] -= 2.0f * c;
        axis = (vec3_t) { column[0], column[1], column[2] };
        if ((axis.x * sign.x) + (axis.y * sign.y) + (axis.z * sign.z) < 0.0f) {
            axis = (vec3_t) { -axis.x, -axis.y, -axis.z };
        }
    }
    float length = length_of(axis);
    return length > 0.0f ? (vec3_t) { axis.x / length, axis.y / length, axis.z / length } : (vec3_t) { 0, 1, 0 };
}

/** A pose between two others. It turns the shortest way. */
static pose_t mix (const pose_t *from, const pose_t *to, float amount) {
    float all[3][3], part[3][3];        // The turn from one to the other, and the part of it
    for (int i = 0; i < 9; i++) {
        const float *a = to->rotation[i / 3], *b = from->rotation[i % 3];
        all[i / 3][i % 3] = (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]);
    }
    vec3_t twice = { all[2][1] - all[1][2], all[0][2] - all[2][0], all[1][0] - all[0][1] };
    float angle = atan2f(length_of(twice), all[0][0] + all[1][1] + all[2][2] - 1.0f);
    vec3_t n = find_axis(all, angle);
    float s = sinf(angle * amount), c = cosf(angle * amount);
    const float axis[3] = { n.x, n.y, n.z };
    const float cross[3][3] = { { 0, -n.z, n.y }, { n.z, 0, -n.x }, { -n.y, n.x, 0 } };
    pose_t pose = {
        .position = {
            from->position.x + ((to->position.x - from->position.x) * amount),
            from->position.y + ((to->position.y - from->position.y) * amount),
            from->position.z + ((to->position.z - from->position.z) * amount),
        },
        .scale = from->scale + ((to->scale - from->scale) * amount),
    };
    for (int i = 0; i < 9; i++) {
        int row = i / 3, column = i % 3;
        part[row][column] = (row == column ? c : 0.0f) + (s * cross[row][column]) + ((1.0f - c) * axis[row] * axis[column]);
    }
    for (int i = 0; i < 9; i++) {
        const float *a = part[i / 3];
        pose.rotation[i / 3][i % 3] = (a[0] * from->rotation[0][i % 3]) + (a[1] * from->rotation[1][i % 3]) + (a[2] * from->rotation[2][i % 3]);
    }
    return pose;
}

pose_t close_view_get_pose (const pose_t *whole_box) {
    if (amount == 0.0f) {
        return *whole_box;
    }
    pose_t pose = get_straight_pose();
    if (turned < 1.0f) {
        float t = turned * turned * (3.0f - (2.0f * turned));
        pose = mix(&turned_from, &pose, t);
        pose.position.z -= 0.5f * sinf(t * (float)M_PI);     // The corners need room
    }
    return mix(whole_box, &pose, close_view_get_amount());
}

void close_view_get_turn (float *yaw, float *pitch) {
    static const float yaws[GAME_MODEL_SIDES] = {
        [GAME_MODEL_RIGHT] = -M_PI_2, [GAME_MODEL_BACK] = M_PI, [GAME_MODEL_LEFT] = M_PI_2,
    };
    *yaw = yaws[place];
    *pitch = place == GAME_MODEL_TOP ? 1.2f : 0.0f;
}

static void go_on (float *value, float goal, float grip, float near) {
    *value += (goal - *value) * grip;
    if (fabsf(goal - *value) < near) {
        *value = goal;
    }
}

bool close_view_update (float seconds, float x, float y) {
    float widths[STEPS_MAX];
    if (step == 0 && amount == 0.0f) {
        return false;
    }
    game_model_get_side(model, kind, place, &side);     // Its image can come later
    get_steps(widths);
    bool turns = next_place != place;
    float grip = 1.0f - expf(-seconds * ZOOM_SPEED);
    go_on(&width, widths[step > 0 && !turns ? get_shown_step() : 1], grip, 1.0f);

    // First the whole side, then away from it or to the next one
    bool is_whole = width == widths[1];
    if (step > 0) {
        amount = fminf(1.0f, amount + (seconds / COME_SECONDS));
    } else if (is_whole) {
        amount = fmaxf(0.0f, amount - (seconds / COME_SECONDS));
        if (amount == 0.0f && has_scans) {
            manual_cache_clear();
        }
    }
    if (turns && is_whole && turned >= 1.0f) {
        turned_from = get_straight_pose();
        place = next_place;
        game_model_get_side(model, kind, place, &side);
        width = get_whole_width(&side);
        goal_x = goal_y = 0.0f;
        turned = 0.0f;
    }
    turned = fminf(1.0f, turned + (seconds / TURN_SECONDS));

    float height = get_height();
    bool can_move = close_view_can_move() && turned >= 1.0f && !turns;
    if (can_move && (x != 0.0f || y != 0.0f)) {
        goal_x = limit_x(center_x, width) + (x * fabsf(x) * MOVE_SPEED * seconds / width);
        goal_y = limit_y(center_y, height) - (y * fabsf(y) * MOVE_SPEED * seconds / height);
        center_x = goal_x;
        center_y = goal_y;
    }
    go_on(&center_x, limit_x(goal_x, width), grip, 0.5f / width);
    go_on(&center_y, limit_y(goal_y, height), grip, 0.5f / height);
    center_x = limit_x(center_x, width);
    center_y = limit_y(center_y, height);

    bool is_out = fabsf(x) > FLICK;
    bool flicked = is_out && !stick_is_out && step > 0 && !close_view_can_move() && amount == 1.0f;
    stick_is_out = is_out;
    return flicked;
}

bool close_view_can_move (void) {
    return step > 0 && get_shown_step() > 1;
}

bool close_view_has_closer (void) {
    float widths[STEPS_MAX];
    return step > 0 && get_shown_step() < get_steps(widths);     // Without a step, there is no side yet
}

bool close_view_has_sides (void) {
    game_model_place_t next;
    return find_next_side(1, &next);
}

/** Whether the side has no edge on the screen. */
static bool fills_screen (void) {
    float left, top;
    get_corner(&left, &top);
    return left <= 0.0f && top <= 0.0f && left + width >= DISPLAY_WIDTH && top + get_height() >= DISPLAY_HEIGHT;
}

/** The lines of a picture that are on the screen. */
static void get_lines (const manual_picture_t *picture, int *first, int *last) {
    float left, top, scale = get_height() / picture->height;
    get_corner(&left, &top);
    *first = MAX(0, (int)(-top / scale));
    *last = MIN(picture->height - 1, (int)((DISPLAY_HEIGHT - top) / scale));
}

static bool want_picture (int sheet, manual_part_t part, manual_want_t want) {
    int first, last;
    get_lines(manual_file_get(sheet, part), &first, &last);
    return manual_cache_want(sheet, part, first, last, want);
}

/** Some lines of a picture, without `edge` pixels at both ends. */
static void draw_lines (int sheet, manual_part_t part, int first, int last, float edge) {
    const manual_picture_t *picture = manual_file_get(sheet, part);
    float left, top, scale_x = width / picture->width, scale_y = get_height() / picture->height;
    int lines = manual_cache_band_height(picture);
    get_corner(&left, &top);
    float x = fmaxf(edge, -left / scale_x);
    for (int band = first / lines; band <= last / lines; band++) {
        uint32_t serial;
        const uint8_t *strips = manual_cache_get(sheet, part, band, &serial);
        if (!strips) {
            continue;
        }
        int y = MAX(first, band * lines);
        block_image_draw(&(block_image_part_t) {
            .strips = strips, .picture_width = picture->width, .first_line = band * lines,
            .x = x, .y = y, .width = fminf(picture->width - edge, (DISPLAY_WIDTH - left) / scale_x) - x, .height = MIN(last + 1, (band + 1) * lines) - y,
            .scale_x = scale_x, .scale_y = scale_y, .screen_x = left + (x * scale_x), .screen_y = top + (y * scale_y),
        });
    }
}

/** The border is only for the edge of the screen. Otherwise the cartridge is there. */
static void draw_scan (int sheet, manual_part_t part) {
    const manual_picture_t *picture = manual_file_get(sheet, part);
    int first, last;
    get_lines(picture, &first, &last);
    rdpq_set_mode_standard();
    rdpq_mode_filter(width == picture->width && get_height() == picture->height ? FILTER_POINT : FILTER_BILINEAR);
    if (fills_screen()) {
        draw_lines(sheet, part, first, last, 0.0f);
        return;
    }
    float across = picture->width / side.width, down = picture->height / side.height;
    int border = roundf(side.border_y * down), corner = border + roundf(side.corner_y * down);
    first = MAX(first, border);
    last = MIN(last, picture->height - 1 - border);
    if (first < corner) {
        draw_lines(sheet, part, first, MIN(last, corner - 1), roundf((side.border_x + side.corner_x) * across));
        first = corner;
    }
    draw_lines(sheet, part, first, last, roundf(side.border_x * across));
}

static void draw_small (void) {
    float left, top;
    get_corner(&left, &top);
    int lines = side.image->height - (2 * side.bar);
    float scale_x = width / side.image->width, scale_y = get_height() / lines;
    int s0 = MAX(0, (int)(-left / scale_x)), t0 = MAX(0, (int)(-top / scale_y));
    int s1 = MIN(side.image->width, (int)ceilf((DISPLAY_WIDTH - left) / scale_x)), t1 = MIN(lines, (int)ceilf((DISPLAY_HEIGHT - top) / scale_y));
    rdpq_set_mode_standard();
    rdpq_mode_filter(FILTER_BILINEAR);
    rdpq_tex_blit(side.image, left + (s0 * scale_x), top + (t0 * scale_y), &(rdpq_blitparms_t) {
        .s0 = s0, .t0 = t0 + side.bar, .width = s1 - s0, .height = t1 - t0, .scale_x = scale_x, .scale_y = scale_y, .filtering = true,
    });
}

bool close_view_begin (void) {
    int sheet = get_sheet(place);
    is_drawn = amount >= 1.0f && turned >= 1.0f && (side.image || sheet >= 0);
    is_large = sheet >= 0 && width > get_whole_width(&side) && width >= manual_file_get(sheet, MANUAL_PAGE)->width * SHRINK_MIN;
    is_complete = false;
    bool has_other = false;
    if (is_drawn && sheet >= 0) {
        manual_cache_begin();
        // The step that is on the screen comes first. The other one makes the next change look sharp from the start.
        is_complete = want_picture(sheet, is_large ? MANUAL_PAGE : MANUAL_SHEET, MANUAL_NEEDED);
        has_other = want_picture(sheet, is_large ? MANUAL_SHEET : MANUAL_PAGE, MANUAL_LATER);
    }
    is_covered = is_complete || (is_large && has_other);
    return is_drawn && (side.image || (fills_screen() && is_covered));
}

bool close_view_is_same (void) {
    static struct {
        float width, center_x, center_y;
        const surface_t *image;
        int place, sheet, is_drawn, is_large, is_complete;
    } last, now;
    now = (typeof(now)) { width, center_x, center_y, side.image, place, get_sheet(place), is_drawn, is_large, is_complete };
    bool same = memcmp(&now, &last, sizeof(now)) == 0 && amount >= 1.0f && turned >= 1.0f && (now.sheet < 0 || is_complete);
    last = now;
    return same;
}

void close_view_draw_again (void) {
    if (is_drawn && get_sheet(place) >= 0) {
        manual_cache_draw_again();
    }
}

bool close_view_covers_label (void) {
    return is_covered;
}

void close_view_draw (void) {
    if (!is_drawn) {
        return;
    }
    int sheet = get_sheet(place);
    if (!is_complete && side.image) {
        draw_small();
    }
    if (sheet >= 0 && (!is_large || !is_complete)) {
        draw_scan(sheet, MANUAL_SHEET);
    }
    if (is_large) {
        draw_scan(sheet, MANUAL_PAGE);
    }
}

void close_view_poll (void) {
    if (looks_for_scans) {
        open_scans();
    } else if (has_scans && cache_state == MANUAL_CACHE_OK) {
        cache_state = manual_cache_poll();      // After an error, the smaller images stay
    }
}

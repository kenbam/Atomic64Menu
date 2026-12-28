/**
 * @file launch_scene.c
 * @brief A cartridge goes into the console and a disk into the 64DD below it, while the game loads
 * @ingroup menu
 *
 * Loading never waits for a frame, except for the last one.
 */

#include <math.h>
#include <string.h>

#include "browser_grid.h"
#include "canvas.h"
#include "cartridge_model.h"
#include "console_model.h"
#include "disk_model.h"
#include "drive_model.h"
#include "fonts.h"
#include "game_name.h"
#include "game_viewer.h"
#include "launch_scene.h"
#include "look.h"
#include "sound.h"
#include "ui_components/constants.h"
#include "utils/memory.h"
#include "utils/utils.h"

#define FRAME_MS        (24)        // Between two frames, for loading
#define DISK_FRAME_MS   (36)        // The disk is drawn again in every frame
#define ARRIVE_SECONDS  (0.36f)
#define BLINK_MS        (70)        // The light of the drive
#define HOVER           (12.0f)     // Between the cartridge and the slot, in millimeters
#define DISK_HOVER      (DRIVE_FRONT_Z - DRIVE_SLOT_Z + 2.0f)
#define DISK_INSIDE_Z   (DRIVE_SLOT_Z + 1.0f - (DISK_LENGTH / 2))
#define TITLE_Y         (380)       // Below the console
#define DISK_TITLE_Y    (424)       // Below the disk
#define TEXT_X          (VISIBLE_AREA_X0 + TEXT_MARGIN_HORIZONTAL)
#define TEXT_WIDTH      (VISIBLE_AREA_WIDTH - (TEXT_MARGIN_HORIZONTAL * 2))
#define DRAWING_BYTES   (640 * 1024)    // For the drawings of the console and the picture of the cartridge
#define DRIVE_BYTES     (160 * 1024)    // For the drawings of the drive and the disk
#define MODEL_BYTES     (320 * 1024)    // For a model with its images, and the console
#define PICTURE_WIDTH   (256)
#define PICTURE_HEIGHT  (184)

/** The size of a millimeter, and how the camera looks at it. */
typedef struct {
    float scale;
    float down;
    float center_y;
} view_t;

/** A cartridge or a disk on its way. */
typedef struct {
    game_model_t *model;
    game_model_kind_t start_kind;
    pose_t start;
    float start_yaw;
    float start_pitch;
    float depth;
} item_t;

static const view_t console_view = { 0.0073f, 0.60f, 268.0f };
static const view_t drive_view = { 0.0062f, 0.52f, 254.0f };
static const view_t both_view = { 0.0052f, 0.52f, 276.0f };

static view_t view;
static item_t cartridge;
static item_t disk;
static char *title = NULL;
static char *mod = NULL;            // Below the title
static float disk_start;            // The progress at which the disk goes in
static uint64_t started;            // In milliseconds. Copying a large pak takes longer than a tick counter lasts.
static uint64_t last_frame;
static bool running = false;
static bool loading;
static bool clicked;
static bool recorded;               // The console and the drive can be drawn
static rspq_block_t *disk_drawing = NULL;
static float drawn_depth;           // Of the disk in this drawing, or -1 while it flies
static surface_t picture;           // The cartridge over the slot. From there on it only slides.


static void set_camera (void) {
    scene3d_set_camera(view.down, display_get_width() / 2, view.center_y);
}

static bool made_room = false;      // In the memory of the look

/** Before the models are made, or they would lie between the free pieces. begin() checks if it was enough. */
static void make_room (size_t bytes) {
    made_room = game_viewer_make_room();
    if (!memory_is_free_in_pieces(bytes, KiB(128))) {
        browser_grid_free_kept();
    }
    while (look_is_active() && !memory_is_free_in_pieces(bytes, KiB(128)) && look_make_room()) {
        made_room = true;
    }
}

/** Take over the model of the viewer, at the same place on the screen. Its camera looks another way. */
static bool take_from_viewer (item_t *item) {
    float camera_down;
    item->model = game_viewer_take_model(&item->start_kind, &item->start, &camera_down);
    if (!item->model) {
        return false;
    }
    float x, y;
    scene3d_project(&item->start, (vec3_t) { 0, 0, 0 }, &x, &y);
    item->start_pitch = atan2f(item->start.rotation[2][1], item->start.rotation[1][1]) + camera_down - view.down;
    item->start_yaw = atan2f(item->start.rotation[0][2], item->start.rotation[0][0]);
    set_camera();
    item->start.position = scene3d_from_screen(x, y);
    return true;
}

/** Start flat on the screen, as the image on the page. */
static void take_from_page (item_t *item, component_rect_t from) {
    float width, height;
    game_model_get_box_size(item->model, &width, &height);
    item->start_kind = GAME_MODEL_BOX;
    item->start = from.width > 0 ?
        scene3d_pose(0, 0, 0, scene3d_from_screen(from.x + (from.width / 2), from.y + (from.height / 2)), from.width / (width * 240.0f)) :
        scene3d_pose(0, 0, 0, (vec3_t) { 0, 1.6f, 0 }, 1.0f);
    item->start_yaw = 0.0f;
    item->start_pitch = -view.down;
}

static bool begin (const char *name) {
    // Without memory for a drawing, libdragon stops the menu.
    rspq_wait();    // Until then the memory that the viewer had is not free
    size_t bytes = disk.model ? DRAWING_BYTES + DRIVE_BYTES : DRAWING_BYTES;
    if (!memory_is_free_in_pieces(bytes, KiB(128))) {
        // Rather a box with drawn sides than no scene
        for (int i = 0; i < 2; i++) {
            game_model_t *model = i == 0 ? cartridge.model : disk.model;
            if (model) {
                game_model_drop_scans(model);
            }
        }
    }
    if (!memory_is_free_in_pieces(bytes, KiB(128))) {
        launch_scene_end(false);
        return false;
    }
    title = strdup(name);
    started = get_ticks_ms();
    last_frame = started - DISK_FRAME_MS;
    loading = false;
    clicked = false;
    recorded = false;
    running = true;
    return true;
}

bool launch_scene_start (menu_t *menu, component_rect_t from) {
    launch_scene_end(false);
    if (!game_model_is_enabled(menu)) {
        return false;
    }
    make_room(DRAWING_BYTES + MODEL_BYTES);
    if (!console_model_init(false)) {
        launch_scene_end(false);
        return false;
    }
    view = console_view;
    disk_start = 1.0f;
    if (!take_from_viewer(&cartridge)) {
        set_camera();
        cartridge.model = game_model_create(menu, false);
        if (!cartridge.model) {
            launch_scene_end(false);
            return false;
        }
        take_from_page(&cartridge, from);
    }
    game_model_load_images(cartridge.model);
    const char *name = menu->load.rom_info.metadata.name;
    char file_name[GAME_NAME_LENGTH];
    game_name_from_file(path_last_get(menu->load.rom_path), file_name, sizeof(file_name));
    mod = strdup(menu->load.rom_info.settings.mod);
    return begin(name[0] ? name : file_name);
}

bool launch_scene_start_disk (menu_t *menu, game_model_t *model, component_rect_t from, const char *name, float cartridge_share) {
    launch_scene_end(false);
    disk.model = model;
    if (!game_model_is_enabled(menu)) {
        launch_scene_end(false);
        return false;
    }
    make_room(DRAWING_BYTES + DRIVE_BYTES + (2 * MODEL_BYTES));
    if (!console_model_init(true) || !drive_model_init()) {
        launch_scene_end(false);
        return false;
    }
    bool has_cartridge = cartridge_share > 0.0f;
    view = has_cartridge ? both_view : drive_view;
    disk_start = cartridge_share;
    if (model || !take_from_viewer(&disk)) {
        set_camera();
        if (!model) {
            launch_scene_end(false);
            return false;
        }
        take_from_page(&disk, from);
    }
    if (has_cartridge) {
        cartridge.model = game_model_create(menu, false);
        if (!cartridge.model) {
            launch_scene_end(false);
            return false;
        }
        // It comes from above, as it is
        cartridge.start_kind = GAME_MODEL_CARTRIDGE;
        cartridge.start = scene3d_pose(0, 0, 0, (vec3_t) { 0, 2.0f, 0 }, view.scale / CARTRIDGE_SCALE);
        cartridge.start_yaw = cartridge.start_pitch = 0.0f;
        game_model_load_images(cartridge.model);
    }
    game_model_load_images(disk.model);
    return begin(name);
}

void launch_scene_end (bool starts_game) {
    if (running) {
        canvas_forget();    // It drew several frames without the canvas
    }
    running = false;
    if (disk_drawing) {
        rspq_wait();
        rspq_block_free(disk_drawing);
        disk_drawing = NULL;
    }
    game_model_free(cartridge.model);
    game_model_free(disk.model);
    cartridge = disk = (item_t) { 0 };
    free(title);
    title = NULL;
    free(mod);
    mod = NULL;
    console_model_free();
    drive_model_free();
    if (picture.buffer) {
        rspq_wait();
        surface_free(&picture);
    }
    if (made_room && !starts_game) {
        made_room = false;
        rspq_wait();    // The background of the look needs the memory of the models
        look_made_room();
    }
}

/** On the black panel of the console. */
static void draw_percent (const pose_t *console, float progress) {
    float x, y;
    scene3d_project(console, (vec3_t) { 0, 40.0f, 86.0f }, &x, &y);
    rdpq_set_mode_standard();       // See render() in canvas.c
    rdpq_text_printf(&(rdpq_textparms_t) { .style_id = STL_DEFAULT, .width = 80, .height = 24, .align = ALIGN_CENTER, .valign = VALIGN_CENTER },
        FNT_DEFAULT, x - 40, y - 12, "%d%%", (int)(progress * 100.0f));
}

static vec3_t get_cartridge_place (float in) {
    float height = (disk.model ? DRIVE_HEIGHT : 0.0f) + CONSOLE_SLOT_Y + HOVER - (in * (HOVER + CONSOLE_SLOT_DEPTH));
    return (vec3_t) { 0, (height + (CARTRIDGE_HEIGHT / 2)) * view.scale, CONSOLE_SLOT_Z * view.scale };
}

static vec3_t get_disk_place (float in) {
    return (vec3_t) { 0, DRIVE_SLOT_Y * view.scale, (DISK_INSIDE_Z + ((1.0f - in) * (DISK_LENGTH + DISK_HOVER))) * view.scale };
}

static void make_picture (void) {
    picture = surface_alloc(FMT_RGBA16, PICTURE_WIDTH, PICTURE_HEIGHT);
    if (!picture.buffer) {
        return;
    }
    pose_t pose = scene3d_pose(0, 0, 0, get_cartridge_place(0.5f), view.scale / CARTRIDGE_SCALE);
    float x, y;
    scene3d_set_camera(view.down, 0, 0);
    scene3d_project(&pose, (vec3_t) { 0, 0, 0 }, &x, &y);
    scene3d_set_camera(view.down, PICTURE_WIDTH / 2, (PICTURE_HEIGHT / 2) - y);
    rdpq_attach(&picture, NULL);
    // Without alpha, so that only the cartridge is copied
    rdpq_clear(RGBA32(0, 0, 0, 0));
    game_model_draw(cartridge.model, GAME_MODEL_CARTRIDGE, &pose);
    rdpq_detach();
}

/** Between where it started and its slot. The box turns once on the way and has changed when its front comes back. */
static pose_t get_pose (const item_t *item, vec3_t slot, float end_pitch, float end_scale, float arrived, float t) {
    vec3_t from = item->start.position;
    vec3_t position = {
        from.x + ((slot.x - from.x) * t),
        from.y + ((slot.y - from.y) * t) + (0.25f * sinf(arrived * (float)M_PI)),
        from.z + ((slot.z - from.z) * t),
    };
    bool changing = item->start_kind == GAME_MODEL_BOX;
    float yaw = (item->start_yaw * (1.0f - t)) + (changing ? 2.0f * (float)M_PI * t : 0.0f);
    return scene3d_pose(yaw, (item->start_pitch * (1.0f - t)) + (end_pitch * t), 0, position, item->start.scale + ((end_scale - item->start.scale) * t));
}

static void draw_arriving (const item_t *item, const pose_t *pose, float t) {
    bool is_box = item->start_kind == GAME_MODEL_BOX && t < 0.5f;
    game_model_draw(item->model, is_box ? GAME_MODEL_BOX : game_model_get_content(item->model), pose);
}

static void draw_cartridge (const pose_t *pose) {
    if (picture.buffer) {
        float x, y;
        scene3d_project(pose, (vec3_t) { 0, 0, 0 }, &x, &y);
        rdpq_set_mode_copy(true);
        rdpq_tex_blit(&picture, (int)x - (PICTURE_WIDTH / 2), (int)(y + 0.5f) - (PICTURE_HEIGHT / 2), NULL);
        rdpq_sync_pipe();       // See canvas_set_copy_mode()
    } else {
        game_model_draw(cartridge.model, GAME_MODEL_CARTRIDGE, pose);
    }
}

static void free_block (void *block) {
    rspq_block_free(block);
}

/** Written to its own memory. In the queue, the CPU would wait until the console before it is drawn. */
static void record_disk (const pose_t *pose, float t) {
    float depth = t < 1.0f ? -1.0f : disk.depth;
    if (disk_drawing && depth >= 0.0f && fabsf(depth - drawn_depth) < 0.001f) {
        return;
    }
    if (disk_drawing) {
        // It has memory of the RDP too, which may still read it
        canvas_leave_block();
        rdpq_call_deferred(free_block, disk_drawing);
    }
    drawn_depth = depth;
    set_camera();
    rspq_block_begin();
    draw_arriving(&disk, pose, t);
    disk_drawing = rspq_block_end();
}

/** The game is already on its way while the console is not there yet. */
static void record_console (const pose_t *console, const pose_t *drive, bool all) {
    set_camera();
    do {
        if (disk.model) {
            drive_model_record(drive);
        }
        recorded = console_model_record(console);
    } while (all && !recorded);
}

static void draw (surface_t *display, float progress, const char *message, bool last) {
    float arrived = last ? 1.0f : fminf(1.0f, (get_ticks_ms() - started) / (ARRIVE_SECONDS * 1000.0f));
    float t = arrived * arrived * (3.0f - (2.0f * arrived));
    set_camera();
    pose_t console = scene3d_pose(0, 0, 0, (vec3_t) { 0, disk.model ? DRIVE_HEIGHT * view.scale : 0.0f, 0 }, view.scale);
    pose_t drive = scene3d_pose(0, 0, 0, (vec3_t) { 0, 0, 0 }, view.scale);
    pose_t cartridge_pose = { 0 }, disk_pose = { 0 };
    if (disk.model) {
        disk_pose = get_pose(&disk, get_disk_place(disk.depth), -(float)M_PI / 2, view.scale / DISK_SCALE, arrived, t);
        game_model_prepare(disk.model);
    }
    if (cartridge.model) {
        cartridge_pose = get_pose(&cartridge, get_cartridge_place(cartridge.depth), 0, view.scale / CARTRIDGE_SCALE, arrived, t);
        game_model_prepare(cartridge.model);
        if (t >= 1.0f && !picture.buffer) {
            make_picture();
        }
    }
    if (disk.model) {
        record_disk(&disk_pose, t);
    }
    if (last && !recorded) {
        record_console(&console, &drive, true);
    }
    rdpq_attach(display, NULL);
    color_t c = game_model_get_color(disk.model ? disk.model : cartridge.model);
    #define SHADE(amount) RGBA32((int)(c.r * (amount)), (int)(c.g * (amount)), (int)(c.b * (amount)), 0xFF)
    set_camera();
    scene3d_gradient(0, display_get_height(), SHADE(0.10f), SHADE(0.85f));
    #undef SHADE

    if (disk.model && recorded) {
        drive_model_draw_behind();
        if (t >= 1.0f) {
            rspq_block_run(disk_drawing);
        }
        bool reading = loading && progress > disk_start;
        drive_model_draw_front(&drive, last || (reading && ((get_ticks_ms() - started) / BLINK_MS) % 2 == 0));
    }
    float in = fmaxf(0.0f, ((cartridge.depth * (HOVER + CONSOLE_SLOT_DEPTH)) - HOVER) / CONSOLE_SLOT_DEPTH);
    if (recorded) {
        console_model_draw_behind(&console, fminf(1.0f, in * 3.0f));
    }
    if (cartridge.model && t >= 1.0f) {
        draw_cartridge(&cartridge_pose);
    }
    // Once everything is in, the power goes on
    if (recorded) {
        console_model_draw_front(&console, last);
        draw_percent(&console, progress);
    }
    if (cartridge.model && t < 1.0f) {
        draw_arriving(&cartridge, &cartridge_pose, t);
    }
    if (disk.model && t < 1.0f) {
        rspq_block_run(disk_drawing);
    }
    int title_y = disk.model ? DISK_TITLE_Y : TITLE_Y;
    canvas_line(STL_DEFAULT, ALIGN_CENTER, TEXT_X, title_y, TEXT_WIDTH, title ? title : "", NULL);
    canvas_line(message ? STL_DEFAULT : STL_YELLOW, ALIGN_CENTER, TEXT_X, title_y + 20, TEXT_WIDTH, message ? message : mod ? mod : "", NULL);
    rdpq_detach_show();
    if (!recorded) {
        record_console(&console, &drive, false);
    }
}

static void draw_when_due (float progress, const char *message, bool last) {
    float ms = get_ticks_ms() - last_frame;
    if (!running || (!last && ms < (disk.model ? DISK_FRAME_MS : FRAME_MS))) {
        return;
    }
    surface_t *display = last ? canvas_get_display() : canvas_try_get_display();
    if (!display) {
        return;
    }
    // The cartridge follows the progress first, then the disk. A disk that is still on its way waits.
    float follow = last ? 1.0f : 1.0f - expf(-ms / 60.0f);
    bool here = last || get_ticks_ms() - started >= ARRIVE_SECONDS * 1000.0f;
    float disk_target = here && progress > disk_start ? (progress - disk_start) / (1.0f - disk_start) : 0.0f;
    cartridge.depth += ((disk_start > 0.0f ? fminf(1.0f, progress / disk_start) : 0.0f) - cartridge.depth) * follow;
    disk.depth += (disk_target - disk.depth) * follow;
    draw(display, progress, message, last);
    // Counted from the end, so that most of the time is left for loading
    last_frame = get_ticks_ms();
}

void launch_scene_draw_waiting (const char *message) {
    draw_when_due(0.0f, message, false);
}

void launch_scene_draw_progress (float progress) {
    bool last = progress >= 1.0f;
    loading = true;
    // The game starts right after the end, so the click has to come a little earlier.
    if (progress >= 0.85f && !clicked) {
        clicked = true;
        sound_play_effect(SFX_INSERT);
    }
    draw_when_due(progress, NULL, last);
}

/**
 * @file look.c
 * @brief Switching between looks, and the parts that every screen has
 * @ingroup menu
 */

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "../browser_grid.h"
#include "../canvas.h"
#include "../cover_pack.h"
#include "../line_layout.h"
#include "../menu_files.h"
#include "../ui_components.h"
#include "../ui_components/constants.h"
#include "../sound.h"
#include "../time_text.h"
#include "../views/views.h"
#include "key_color.h"
#include "look_draw.h"
#include "look_labels.h"
#include "utils/memory.h"
#include "utils/utils.h"

#define ACTIONS_MAX     (12)
#define ACTION_CHARS    (48)
#define KEY_HEIGHT      (19)
#define TAB_CALM_SECONDS (0.25f)    // After a faster change the tab doesn't drop
#define TABS_MAX        (8)
#define IMAGE_SIZE_MAX  (KiB(320))
#define RETRY_FRAMES    (60)

static const look_t *const looks[] = { NULL, &look_friday, &look_atomic, &look_poster };
const look_t *look_active = NULL;
float look_dt = 0.016f;
float look_tab_for = 0.0f;

static sprite_t *sprites[LOOK_IMAGES_MAX];
static surface_t images[LOOK_IMAGES_MAX];
static look_screen_t next_screen = LOOK_PLAIN, screen = LOOK_PLAIN;
static uint32_t last_ticks;
static int images_freed = 0;
static int images_wait = 0;           // Frames until the missing ones are tried again
static int room_made = 0;             // Steps of look_make_room()

static const char **tab_names;
static int tab_count, tab_selected;
static spring_t tab_x, tab_width;

typedef struct {
    char key[16];
    char text[ACTION_CHARS];
    bool is_off;
    uint8_t order;
} action_t;

static bool is_error = false;           // The next dialog
static int dialog_text = STL_DEFAULT;   // Color in the last one

static action_t actions[ACTIONS_MAX];
static int action_count;
#define ACTION_GAP  (6)             // At least. There are 5 more pixels behind each text.
static char status[40];
static int last_position;             // Its width is kept free, so that the controls stay in their places
static bool has_status = false;       // The clock can't have the place
static bool is_clock = false;
static bool is_note = false, is_warning = false;

int look_count (void) {
    return sizeof(looks) / sizeof(looks[0]);
}

const char *look_name (int look) {
    return look > 0 && look < look_count() ? looks[look]->name : "Classic";
}

bool look_can_change (void) {
    return is_memory_expanded();
}

bool look_is_active (void) {
    return look_active != NULL;
}

bool look_is_busy (void) {
    return look_covers_are_loading() || view_load_rom_is_preparing();
}

const surface_t *look_image_get (int index) {
    return images[index].buffer ? &images[index] : NULL;
}

static void free_images (void) {
    images_freed++;
    for (int i = 0; i < LOOK_IMAGES_MAX; i++) {
        if (sprites[i]) {
            sprite_free(sprites[i]);
        }
        sprites[i] = NULL;
        images[i] = (surface_t) { 0 };
    }
}

static void unload (void) {
    // The old look has to be gone before the new one needs the memory. Not every look has a background to keep.
    canvas_keep_background(false);      // Waits for the RSP
    canvas_keep_background(true);
    if (look_active && look_active->close) {
        look_active->close();
    }
    look_text_close();
    look_labels_free();
    look_covers_free();
    look_rows_free();
    look_lists_close();
    free_images();
    look_active = NULL;
}

/** sprite_load() stops the menu when the memory is full, so try it first. A look has to work without its pictures. */
static void load_images (const look_t *look) {
    images_wait = 0;
    if (!menu_files_are_there()) {
        return;
    }
    for (int i = 0; i < LOOK_IMAGES_MAX && look->images[i]; i++) {
        if (sprites[i]) {
            continue;
        }
        if (!memory_is_free(IMAGE_SIZE_MAX + KiB(32))) {
            images_wait = RETRY_FRAMES;     // Looking takes a few microseconds, opening the file takes longer
            return;
        }
        char path[48];
        snprintf(path, sizeof(path), "rom:/%s.sprite", look->images[i]);
        FILE *file = fopen(path, "rb");
        if (!file) {
            continue;
        }
        fclose(file);
        sprites[i] = sprite_load(path);
        images[i] = sprite_get_pixels(sprites[i]);
    }
}

bool look_make_room (void) {
    if (room_made == 0) {
        ui_components_cover_move_stop();    // Shows a cover of the grid
        browser_grid_clear();
        view_discover_free_covers();
        view_load_rom_free_prepared();
        while (ui_components_boxart_forget_oldest());
        canvas_keep_background(false);      // Waits for the RSP, which also frees those covers
        line_layout_free();                 // This and the index lie in the middle of the free memory
        if (!is_memory_expanded()) {
            cover_pack_free_index();
        }
        if (look_active && look_active->close) {
            look_active->close();
        }
        look_labels_free();
        look_text_free(true);
        look_covers_free();
        look_rows_free();
        room_made = 1;
        return true;
    }
    if (room_made == 1 && look_active) {
        rspq_wait();
        if (look_active->close) {
            look_active->close();       // What was drawn since the first step
        }
        look_labels_free();
        free_images();
        canvas_forget();
        room_made = 2;
        return true;
    }
    return false;
}

bool look_has_made_room (void) {
    return room_made > 0;
}

int look_get_images_freed (void) {
    return images_freed;
}

void look_made_room (void) {
    if (room_made > 0) {
        canvas_keep_background(true);       // First, because it needs the largest piece
    }
    if (room_made == 2 && look_active) {
        load_images(look_active);
    }
    room_made = 0;
}

bool look_use (int number, int theme) {
    if (number < 0 || number >= look_count()) {
        number = 0;     // From the settings of a newer menu
    }
    const look_t *look = number > 0 && look_can_change() ? looks[number] : NULL;
    if (look && look == look_active) {
        return true;
    }
    if (look && !menu_files_are_there()) {
        return false;
    }
    bool had_look = look_active != NULL;
    unload();
    if (look) {
        ui_components_background_keep_a_moment();
        int count = 0;
        while (count < FONTS_LOOK_MAX && look->fonts[count]) {
            count++;
        }
        if (look_lists_open() && look_text_open() && fonts_use(look->fonts, count, look->colors, look->color_count)) {
            look_active = look;
            ui_components_set_palette(&look->palette);
            load_images(look);
            sound_use_effects(look->sounds);
            tab_x.started = tab_width.started = false;
            return true;
        }
    }
    look_lists_close();
    look_text_close();
    fonts_use(NULL, 0, NULL, 0);
    ui_components_set_theme(theme);
    sound_use_effects(NULL);
    if (look || had_look) {
        ui_components_background_restore();
    }
    return number == 0 || !look_can_change();
}

void look_begin_screen (look_screen_t which) {
    next_screen = which == LOOK_GRID && look_active && !look_active->grid_tile ? LOOK_PLAIN : which;
}

bool look_is_screen (look_screen_t which) {
    return look_active && screen == which;
}

void look_begin_error (void) {
    is_error = look_active != NULL;
}

static void set_dialog_styles (void) {
    fonts_set_page_styles(is_error && look_active->error_styles[0] ? look_active->error_styles : NULL);
}

void look_begin_dialog (void) {
    if (look_active) {
        set_dialog_styles();
    }
}

int look_dialog_selected_style (void) {
    return look_active ? look_active->dialog_selected_color : STL_DEFAULT;
}

int look_page_style (int style) {
    return look_active && look_active->page_styles[0] && style < FONTS_PAGE_STYLES ? look_active->page_styles[style] : style;
}

static int draw_action (const action_t *action, int x, int y, int text_color, bool measure) {
    const look_t *look = look_active;
    const type_t type = { .font = 0, .color = STL_DEFAULT }, centered = { .font = 0, .color = STL_DEFAULT, .align = ALIGN_CENTER };
    const char *key = strcmp(action->key, "Start") == 0 ? "START" : action->key;
    bool round = key[1] == '\0' && (key[0] == 'A' || key[0] == 'B');
    int key_width = round ? KEY_HEIGHT : MAX(KEY_HEIGHT + 2, look_text_width(&type, key) + 10);
    int width = action->text[0] ? look_text_width(&type, action->text) + 5 : 0;
    if (!measure) {
        color_t color = key_color(key, action->is_off);
        area_t area = look_area(x, y, key_width, KEY_HEIGHT);
        if (look->key) {
            look->key(area, color, round);
        } else {
            look_rect(area, color);
        }
        look_text(&centered, key_letter_style(key, action->is_off), x, y + 15, key_width, key);
        if (width) {
            look_text(&type, action->is_off ? STL_GRAY : text_color, x + key_width + 5, y + 15, width - 3, action->text);
        }
    }
    return key_width + width;
}

static int measure_actions (void) {
    int all = 0;
    for (int i = 0; i < action_count; i++) {
        all += draw_action(&actions[i], 0, 0, STL_DEFAULT, true) + (i ? ACTION_GAP : 0);
    }
    return all;
}

static void remove_action (const char *text) {
    for (int i = 0; i < action_count; i++) {
        if (strcmp(actions[i].text, text) == 0) {
            action_count--;
            memmove(&actions[i], &actions[i + 1], (action_count - i) * sizeof(actions[0]));
            return;
        }
    }
}

/** Of the widest time, so that the clock doesn't come and go with the digits. */
static int get_clock_width (const type_t *type) {
    static const look_t *measured = NULL;
    static int width;
    if (measured != look_active) {
        measured = look_active;
        int day = 0;
        width = 0;
        for (int i = 0; i < 20; i++) {
            char text[32];
            time_text_date(&(struct tm) { .tm_mon = i % 12 }, false, text, sizeof(text));
            text[strcspn(text, " ")] = '\0';
            width = MAX(width, look_text_width(type, text));
            char rest[] = " 00, 00:00 AM";
            for (char *c = rest; *c; c++) {
                *c = *c == '0' ? '0' + (i % 10) : *c == 'A' && i >= 10 ? 'P' : *c;
            }
            day = MAX(day, look_text_width(type, rest));
        }
        width += day;
    }
    return width;
}

static char slip_text[32];
static bool wants_slip = false, is_slip_taken = false;

static spring_t slip_out = { .started = true };      // It starts inside.

int look_slip_height (void) {
    return look_active->slip && slip_out.value > 0.01f ? look_active->slip_height : 0;
}

static void draw_slip (void) {
    if (!look_active->slip || !slip_text[0]) {
        return;
    }
    look_step(&slip_out, wants_slip && !is_slip_taken ? 1.0f : 0.0f, 160, 22);
    if (screen != LOOK_PLAIN && screen != LOOK_GAME && slip_out.value > 0.01f) {
        look_active->slip(slip_text, slip_out.value);
    }
    wants_slip = false;
}

void look_take_slip (void) {
    is_slip_taken = is_slip_taken || slip_text[0];
}

static void draw_actions (void) {
    if (!look_active) {
        return;
    }
    fonts_set_page_styles(NULL);
    const int left = 38, right = 602;
    const type_t type = { .font = 0, .color = STL_DEFAULT, .align = ALIGN_RIGHT };
    for (int i = 1; i < action_count; i++) {
        action_t now = actions[i];
        int j = i;
        for (; j > 0 && actions[j - 1].order > now.order; j--) {
            actions[j] = actions[j - 1];
        }
        actions[j] = now;
    }
    int rows = screen == LOOK_PLAIN ? 2 : 1;
    int y = screen == LOOK_PLAIN ? LAYOUT_ACTIONS_SEPARATOR_Y + 10 : look_active->actions_y;
    int all = measure_actions();
    char last[40];
    snprintf(last, sizeof(last), "%d/%d", last_position, last_position);
    int status_width = !status[0] ? 0 : is_clock ? get_clock_width(&type) + 4 : look_text_width(&type, has_status && !is_note ? last : status) + 12;
    if (rows == 1 && all > right - left) {
        remove_action("Other games");       // Discover is the first page, so the way to the others is worth more
        all = measure_actions();
    }
    if (has_status && rows == 1) {
        if (all + status_width > right - left) {
            remove_action("Random");
            all = measure_actions();
        }
        // The tabs are in sight, the place in the list is not.
        if (all + status_width > right - left) {
            remove_action("Tabs");
            all = measure_actions();
        }
        // A warning is only there for a few seconds, so it can hide the last hints.
        status_width = !is_warning && all + status_width > right - left ? 0 : status_width;
        if (all > right - left) {
            remove_action("Tabs");
        }
    }
    if (rows == 2) {
        // Not a second row for a clock alone, but for any other text
        if (all + status_width <= right - left) {
            rows = 1;
        } else if (is_clock && all <= right - left) {
            rows = 1;
            status_width = 0;
        }
    }
    int first = 0;
    for (int row = 0; row < rows; row++, y += 23) {
        // The text at the right is in the last row.
        int room = right - left - (row == rows - 1 ? status_width : 0);
        int widths = 0, last = first;
        for (; last < action_count; last++) {
            int width = draw_action(&actions[last], 0, 0, STL_DEFAULT, true);
            if (widths + width + ((last - first) * ACTION_GAP) > room) {
                break;
            }
            widths += width;
        }
        int gap = last > first + 1 ? MIN(20, (room - widths) / (last - first)) : 0;
        for (int x = left; first < last; first++) {
            x += draw_action(&actions[first], x, y, STL_DEFAULT, false) + gap;
        }
        if (row == rows - 1 && status_width) {
            look_text(&type, is_warning ? STL_YELLOW : STL_DEFAULT, right - status_width, y + 15, status_width, status);
        }
    }
    draw_slip();
    action_count = 0;
    status[0] = '\0';
    has_status = is_note = is_warning = false;
}

void look_draw_background (void) {
    uint32_t now = TICKS_READ();
    look_dt = fmaxf(0.0f, fminf(0.05f, TICKS_DISTANCE(last_ticks, now) / (float)TICKS_PER_SECOND));     // Negative after a pause of 46 seconds
    last_ticks = now;
    screen = next_screen;
    next_screen = LOOK_PLAIN;
    action_count = 0;
    status[0] = '\0';
    has_status = is_note = is_warning = false;
    tab_names = NULL;
    look_tab_for += look_dt;
    canvas_before_show(draw_actions);
    if (images_wait > 0 && room_made == 0 && --images_wait == 0) {
        load_images(look_active);
        if (images_wait == 0) {
            canvas_forget();
        }
    }
    look_labels_poll(screen == LOOK_GRID);
    if (look_active->background) {
        look_active->background(screen);
    } else {
        canvas_fill(0, 0, DISPLAY_WIDTH, DISPLAY_HEIGHT, look_active->palette.dialog_bg);
    }
}

void look_draw_no_background (void) {
    screen = LOOK_PLAIN;
    canvas_before_show(draw_actions);
}

static void draw_panel (area_t area, look_panel_t kind) {
    if (look_active->panel) {
        look_active->panel(area, kind);
        return;
    }
    const int b = 2;
    canvas_fill(area.x0 - b, area.y0 - b, area.x1 + b, area.y1 + b, look_active->palette.border);
    canvas_fill(area.x0, area.y0, area.x1, area.y1, look_active->palette.dialog_bg);
}

static void draw_tabs (void) {
    const look_t *look = look_active;
    box_t box = look->tabs.w ? look->tabs : (box_t) { VISIBLE_AREA_X0, VISIBLE_AREA_Y0, VISIBLE_AREA_WIDTH, TAB_HEIGHT };
    int count = MIN(tab_count, TABS_MAX);
    int x[TABS_MAX], width[TABS_MAX], text = 0;
    for (int i = 0; i < count; i++) {
        width[i] = look_text_width(&look->tab_text, tab_names[i]);
        text += width[i];
    }
    int room = count == 1 ? 40 : (box.w - text - ((count - 1) * look->tab_gap)) / count;
    for (int i = 0, at = box.x; i < count; i++) {
        x[i] = at;
        width[i] += room;
        at += width[i] + look->tab_gap;
    }
    int selected = MAX(0, MIN(tab_selected, count - 1));
    look_step(&tab_x, x[selected], 300, 35);
    look_step(&tab_width, width[selected], 300, 35);
    static spring_t drop;
    static int last_selected = -1;
    static float still_for = 0.0f;
    if (selected != last_selected) {
        if (last_selected >= 0 && still_for > TAB_CALM_SECONDS) {
            drop.value = -look->tab_drop;
            drop.speed = 0;
        }
        last_selected = selected;
        still_for = 0.0f;
    }
    still_for += look_dt;
    look_step(&drop, 0, 500, 16);
    int down = lroundf(drop.value);
    if (look->tab) {
        for (int i = 0; i < count; i++) {
            look->tab(look_area(x[i], box.y, width[i], box.h), false);
        }
        look->tab(look_area(tab_x.value, box.y + down, tab_width.value, box.h), true);
    }
    type_t type = look->tab_text;
    type.align = ALIGN_CENTER;
    for (int i = 0; i < count; i++) {
        // The name changes its color when the moving tab is behind most of it.
        float name_x = x[i] + (room / 2), name_width = width[i] - room;
        float covered = fminf(name_x + name_width, tab_x.value + tab_width.value) - fmaxf(name_x, tab_x.value);
        bool on = covered > name_width / 2;
        look_text(&type, on ? look->tab_selected_color : type.color, x[i], box.y + box.h - 5 + (on ? down : 0), width[i], tab_names[i]);
    }
}

void look_draw_tabs (const char **names, int count, int selected) {
    if (count != tab_count || selected != tab_selected) {
        look_tab_for = 0.0f;
    }
    tab_names = names;
    tab_count = count;
    tab_selected = selected;
}

void look_draw_frame (bool tabbed) {
    if (screen == LOOK_PLAIN) {
        int top = tabbed ? VISIBLE_AREA_Y0 + TAB_HEIGHT + BORDER_THICKNESS : VISIBLE_AREA_Y0;
        draw_panel((area_t) { VISIBLE_AREA_X0, top, VISIBLE_AREA_X1, LAYOUT_ACTIONS_SEPARATOR_Y }, PANEL_PAGE);
        draw_panel((area_t) { VISIBLE_AREA_X0, LAYOUT_ACTIONS_SEPARATOR_Y + 6, VISIBLE_AREA_X1, VISIBLE_AREA_Y1 }, PANEL_ACTIONS);
        fonts_set_page_styles(look_active->page_styles[0] ? look_active->page_styles : NULL);
    }
    if (!look_active->is_flat) {
        canvas_end_background(look_active->is_background_fast);
    }
    if (tab_names && tab_count > 0) {
        draw_tabs();
    }
}

void look_draw_title (const char *text) {
    if (look_active->head) {
        look_active->head(text);
        return;
    }
    type_t type = look_active->page_title;
    type.align = ALIGN_CENTER;
    if (look_active->title_board) {
        look_active->title_board(MIN(look_text_width(&type, text), VISIBLE_AREA_WIDTH - 24));
    }
    look_text(&type, type.color, VISIBLE_AREA_X0 + 12, VISIBLE_AREA_Y0 + 21 - look_active->title_rise, VISIBLE_AREA_WIDTH - 24, text);
}

void look_draw_dialog (area_t area) {
    // The controls are behind it.
    draw_actions();
    look_glass((area_t) { 0, 0, DISPLAY_WIDTH, DISPLAY_HEIGHT }, RGBA32(0, 0, 0, look_active->dialog_shade));
    draw_panel(area, is_error ? PANEL_ERROR : PANEL_DIALOG);
    set_dialog_styles();
    dialog_text = fonts_page_style(STL_DEFAULT);
    is_error = false;
}

bool look_draw_scrollbar (area_t bar, area_t knob) {
    if (!look_active || !look_active->scrollbar) {
        return false;
    }
    look_active->scrollbar(bar, knob);
    return true;
}

void look_draw_query (const char *text) {
    if (look_active && look_active->query && text[0]) {
        look_active->query(text);
    }
}

bool look_has_steady_rows (void) {
    return look_active && look_active->has_steady_rows;
}

bool look_draw_launch (float progress, const char *title) {
    if (!look_active || !look_active->launch) {
        return false;
    }
    look_active->launch(progress, title);
    return true;
}

bool look_has_selection (void) {
    return look_active && look_active->selection;
}

void look_draw_selection (area_t area) {
    if (look_active->selection) {
        look_active->selection(area, 0.0f);
    } else {
        look_rect(area, look_active->palette.context_menu_highlight);
    }
}

/** Copies without the styles of the menu's texts. Returns true if the end was gray. */
static bool copy_plain (char *out, size_t size, const char *text, size_t length) {
    bool gray = false;
    size_t used = 0;
    for (size_t i = 0; i < length && used < size - 1; i++) {
        if (text[i] == '^' && i + 2 < length && text[i + 1] == '0') {
            // The last one only ends the style
            gray = text[i + 2] == '0' + STL_GRAY || (gray && i + 3 >= length);
            i += 2;
            continue;
        }
        out[used++] = text[i];
        // "^^" and "$$" are one character
        i += (text[i] == '^' || text[i] == '$') && i + 1 < length && text[i + 1] == text[i];
    }
    while (used > 0 && out[used - 1] == ' ') {
        used--;
    }
    out[used] = '\0';
    return gray;
}

/** "A: Open". Returns false if it isn't a control. */
static bool parse_action (action_t *action, const char *plain) {
    const char *colon = strstr(plain, ": ");
    if (!colon || colon - plain >= (int)sizeof(action->key)) {
        return false;
    }
    strlcpy(action->key, plain, colon - plain + 1);      // Every frame, and snprintf is slow
    const char *name = colon + 2;
    strlcpy(action->text, strcmp(name, "Search, settings") == 0 ? "Menu" : name, sizeof(action->text));
    return true;
}

int look_draw_keys (const char *text, int x, int y, int width, bool measure) {
    enum { GAP = 16, KEYS_MAX = 4 };
    action_t keys[KEYS_MAX];
    int count = 0, all = 0;
    while (*text && count < KEYS_MAX) {
        // They are apart by two spaces or more, a bar, or a new line.
        size_t length = strcspn(text, "|\n");
        const char *spaces = strstr(text, "  ");
        length = spaces && spaces < text + length ? (size_t)(spaces - text) : length;
        while (length > 0 && text[length - 1] == ' ') {
            length--;
        }
        char plain[ACTION_CHARS + 12];
        action_t *key = &keys[count];
        key->is_off = copy_plain(plain, sizeof(plain), text, length);
        if (parse_action(key, plain)) {
            all += draw_action(key, 0, 0, STL_DEFAULT, true) + (count++ ? GAP : 0);
        }
        text += length;
        text += strspn(text, " |\n");
    }
#ifdef FEATURE_PERF_TRACE
    assertf(!*text, "More than %d buttons in a dialog", KEYS_MAX);
#endif
    if (!measure) {
        x += (width - all) / 2;
        for (int i = 0; i < count; i++) {
            x += draw_action(&keys[i], x, y, dialog_text, false) + GAP;
        }
        dialog_text = STL_DEFAULT;
    }
    return all;
}

int look_draw_key_table (const char *text, int x, int y, int width, int text_color, bool measure) {
    enum { ROW = KEY_HEIGHT + 4 };
    int height = 0;
    for (; *text; height += ROW) {
        size_t line = strcspn(text, "\n");
        for (const char *at = text, *end = text + line; at < end;) {
            const char *gap = strstr(at, "  ");
            size_t length = (gap && gap < end ? gap : end) - at;
            char plain[ACTION_CHARS + 12];
            action_t key = { 0 };
            snprintf(plain, sizeof(plain), "%.*s", (int)length, at);
            if (!measure && parse_action(&key, plain)) {
                draw_action(&key, x + (at == text ? 0 : width / 2), y + height, text_color, false);
            }
            at += length;
            at += strspn(at, " ");
        }
        text += line + (text[line] == '\n');
    }
    return height;
}

/** The order of the keys is the same on all screens. */
static void add_action (const char *text, size_t length) {
    static const char *keys[] = { "A", "B", "Start", "R", "Z", "L" };
    while (length > 0 && *text == ' ') {
        text++;
        length--;
    }
    while (length > 0 && text[length - 1] == ' ') {
        length--;
    }
    if (length == 0 || action_count == ACTIONS_MAX) {
        return;
    }
    action_t *action = &actions[action_count];
    char plain[ACTION_CHARS + 12];
    action->is_off = copy_plain(plain, sizeof(plain), text, length);
    // "◀ Controller 1 ▶" is chosen with left and right.
    size_t arrow = strlen("◀ "), end = strlen(plain);
    if (end > 2 * arrow && end - (2 * arrow) < sizeof(action->text) && strncmp(plain, "◀ ", arrow) == 0 && strcmp(&plain[end - arrow], " ▶") == 0) {
        strcpy(action->key, "◀ ▶");
        strlcpy(action->text, &plain[arrow], end - (2 * arrow) + 1);
        action->order = 10;
        action_count++;
        return;
    }
    if (!parse_action(action, plain)) {
        if (!has_status) {
            is_clock = false;
            snprintf(status, sizeof(status), "%.39s", plain);
        }
        return;
    }
    action->order = 10;
    for (int i = 0; i < (int)(sizeof(keys) / sizeof(keys[0])); i++) {
        if (strcmp(action->key, keys[i]) == 0) {
            action->order = i;
        }
    }
    action_count++;
}

void look_draw_actions (const char *text) {
    while (*text) {
        size_t length = strcspn(text, "|\n");
        add_action(text, length);
        text += length;
        text += *text != '\0';
    }
}

void look_draw_status (const char *text) {
    if (!has_status) {
        is_clock = true;
        strlcpy(status, text, sizeof(status));
    }
}

void look_draw_note (const char *text, bool warning, bool is_welcome) {
    // The slip is for a game that comes back
    if (is_welcome && look_active->slip && screen != LOOK_PLAIN && screen != LOOK_GRID) {
        strlcpy(slip_text, text, sizeof(slip_text));
        wants_slip = true;
        return;
    }
    strlcpy(status, text, sizeof(status));
    is_clock = false;
    has_status = is_note = true;
    is_warning = warning;
}

void look_draw_position (int selected, int count) {
    snprintf(status, sizeof(status), "%d/%d", selected + 1, count);
    last_position = count;
    is_clock = false;
    has_status = true;
}

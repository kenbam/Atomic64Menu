/**
 * @file virtual_pak.c
 * @brief Controller Paks kept on the SD card, up to four for each game
 * @ingroup menu
 *
 * While a real pak holds a virtual one, its first block has a marker. The marker is written before
 * anything else and removed after everything else. So whatever happens in between, a marked pak is
 * the right one to put the player's saves on, and no other pak is.
 *
 * Games select the first bank with a write of zeros. Some paks without banks take it for a write to
 * the first block, and the marker is gone. The ID after it tells that it is still the same pak.
 */

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <rdk.h>

#include "libdragon/pak_detect.h"
#include "menu_paths.h"
#include "pak_backup.h"
#include "pak_banks.h"
#include "pak_image.h"
#include "path.h"
#include "rom_info.h"
#include "sound.h"
#include "utils/fs.h"
#include "utils/hash.h"
#include "utils/ini_file.h"
#include "utils/safe_file.h"
#include "utils/text_scan.h"
#include "virtual_pak.h"

#define SESSION_FILE        "/" MENU_DIR "/virtual_pak_session.ini"
#define BACKUP_FILE         "_controller1_physical_backup.pak"
#define TITLE_FILE          "title.txt"
#define PORT                (0)
#define PORT_COUNT          (4)
#define MARKER_TEXT         PAK_MARKER_TEXT

typedef enum {
    PHASE_NONE = 0,
    PHASE_IN_GAME = 1,          // the pak has progress that isn't on the card yet
    PHASE_IN_GAME_OLD = 2,      // the same, from older versions
    PHASE_PUT_BACK = 3,         // only the player's own saves are left to put back
} phase_t;

typedef struct {
    bool active;
    bool unreadable;            // there may be a session, but its file can't be read
    int phase;
    virtual_pak_entry_t entry;
    char pak_path[512];
    char backup_path[512];
    uint8_t marker[PAK_LABEL_SIZE];
    bool has_marker;            // sessions of older versions don't
    char backup_hash[20];
    int pak_banks;              // that the pak has for sure, or 0
} session_t;

static char session_path[512];
static char backup_folder[512];     // Also where the first player's virtual paks are
static char root_path[256];
static char metadata_path[512];
static int ports_looked_at;         // whose first bank was selected to find a pak, one bit each


static void read_marker (const char *hex, session_t *session) {
    session->has_marker = strlen(hex) == PAK_LABEL_SIZE * 2;
    for (int i = 0; i < PAK_LABEL_SIZE && session->has_marker; i++) {
        unsigned int value;
        session->has_marker = text_scan(hex + (i * 2), "%2x", &value) == 1;
        session->marker[i] = value;
    }
}

static void session_load (session_t *session) {
    memset(session, 0, sizeof(*session));
    mini_t *ini = ini_load(session_path);
    if (!ini || mini_value_exists(ini, "session", "active") != MINI_OK) {
        // An empty or broken file can't tell if there was a session.
        session->unreadable = !file_is_missing(session_path);
        mini_free(ini);
        snprintf(session->entry.title, sizeof(session->entry.title), "the last game");
        snprintf(session->backup_path, sizeof(session->backup_path), "%s/%s", backup_folder, BACKUP_FILE);
        return;
    }
    session->active = mini_get_bool(ini, "session", "active", false);
    session->phase = mini_get_int(ini, "session", "phase", PHASE_NONE);
    session->entry.number = mini_get_int(ini, "session", "slot", 1);
    snprintf(session->entry.game_id, sizeof(session->entry.game_id), "%s", mini_get_string(ini, "session", "game_id", ""));
    snprintf(session->entry.title, sizeof(session->entry.title), "%s", mini_get_string(ini, "session", "title", session->entry.game_id));
    snprintf(session->pak_path, sizeof(session->pak_path), "%s", mini_get_string(ini, "session", "pak_path", ""));
    snprintf(session->backup_path, sizeof(session->backup_path), "%s", mini_get_string(ini, "session", "backup_path", ""));
    if (!session->backup_path[0]) {
        snprintf(session->backup_path, sizeof(session->backup_path), "%s/%s", backup_folder, BACKUP_FILE);
    }
    snprintf(session->backup_hash, sizeof(session->backup_hash), "%s", mini_get_string(ini, "session", "backup_hash", ""));
    session->pak_banks = mini_get_int(ini, "session", "pak_banks", 0);
    read_marker(mini_get_string(ini, "session", "marker", ""), session);
    mini_free(ini);
}

static bool session_save (const session_t *session) {
    mini_t *ini = mini_create(session_path);
    if (!ini) {
        return false;
    }
    char marker[(PAK_LABEL_SIZE * 2) + 1] = "";
    for (int i = 0; i < PAK_LABEL_SIZE && session->has_marker; i++) {
        snprintf(marker + (i * 2), 3, "%02X", session->marker[i]);
    }
    mini_set_bool(ini, "session", "active", session->active);
    mini_set_int(ini, "session", "phase", session->phase);
    mini_set_int(ini, "session", "slot", session->entry.number);
    mini_set_string(ini, "session", "game_id", session->entry.game_id);
    mini_set_string(ini, "session", "title", session->entry.title);
    mini_set_string(ini, "session", "pak_path", session->pak_path);
    mini_set_string(ini, "session", "backup_path", session->backup_path);
    mini_set_string(ini, "session", "backup_hash", session->backup_hash);
    mini_set_int(ini, "session", "pak_banks", session->pak_banks);
    mini_set_string(ini, "session", "marker", marker);
    bool ok = ini_save(ini);
    mini_free(ini);
    return ok;
}

static pak_err_t session_end (void) {
    session_t session = {0};
    return session_save(&session) ? PAK_OK : PAK_ERR_FILE_WRITE;
}

static void hash_to_text (const pak_hashes_t *hashes, char *out, size_t size) {
    snprintf(out, size, "%016" PRIX64, hashes->of_all);
}

static bool read_first_page (const char *path, uint8_t page[PAK_PAGE_SIZE]) {
    FILE *f = pak_banks_open(path);
    bool read = f && fread(page, 1, PAK_PAGE_SIZE, f) == PAK_PAGE_SIZE;
    if (f) {
        fclose(f);
    }
    return read;
}

/** Look at the file of a virtual pak. */
static pak_err_t check_virtual_pak (const char *path, uint8_t first_page[PAK_PAGE_SIZE], int *banks) {
    pak_contents_t *contents = malloc(sizeof(*contents));
    pak_err_t err = contents ? pak_file_check(path, contents, banks) : PAK_ERR_MEMORY;
    free(contents);
    return err == PAK_OK && !read_first_page(path, first_page) ? PAK_ERR_FILE_READ : err;
}

/** Where the banks for pak_io_write_banks() come from. */
typedef struct {
    FILE *wanted;                       // what goes on the pak. Later banks stay as they are.
    const char *wanted_path;
    pak_hashes_t wanted_hashes;
    const uint8_t *wanted_label;        // first block instead of the one in the file, or NULL
    uint8_t *wanted_data;               // memory for one bank
    FILE *current;                      // a copy of what is on the pak now, or NULL
    const uint8_t *current_label;       // first block instead of the one in the copy, or NULL
    const pak_hashes_t *current_hashes; // of the pak, or NULL if it wasn't read
    uint8_t *current_data;
} source_t;

/** The card is faster than the pak. The hash tells whether a file has the same as the pak. */
static const uint8_t *get_current (void *context, int bank) {
    source_t *source = context;
    if (!source->current_hashes) {
        return NULL;
    }
    if (source->current && pak_banks_read(source->current, bank, source->current_data, NULL)) {
        if (bank == 0 && source->current_label) {
            memcpy(source->current_data, source->current_label, PAK_LABEL_SIZE);
        }
        if (fnv1a64_buf(source->current_data, PAK_BANK_SIZE) == source->current_hashes->of_bank[bank]) {
            return source->current_data;
        }
    }
    // A virtual pak with fewer banks leaves the others as they were.
    bool same = source->wanted && bank < source->wanted_hashes.banks && pak_banks_read(source->wanted, bank, source->current_data, source->current_hashes);
    return same ? source->current_data : NULL;
}

static pak_err_t get_wanted (void *context, int bank, const uint8_t *current, const uint8_t **pages) {
    source_t *source = context;
    if (bank >= source->wanted_hashes.banks) {
        pak_io_set_pages(pages, current, PAK_BANK_PAGES);
        return PAK_OK;
    }
    if (!pak_banks_read_again(&source->wanted, source->wanted_path, bank, source->wanted_data, &source->wanted_hashes)) {
        return bank == 0 ? PAK_ERR_FILE_READ : PAK_ERR_FILE_LOST;
    }
    if (bank == 0 && source->wanted_label) {
        memcpy(source->wanted_data, source->wanted_label, PAK_LABEL_SIZE);
    }
    pak_io_set_pages(pages, source->wanted_data, PAK_BANK_PAGES);
    return PAK_OK;
}

static pak_err_t write_pak (open_pak_t *pak, source_t *source, pak_label_order_t order, pak_progress_t progress, const char *message) {
    source->current_data = pak->bank_data;
    pak_banks_t banks = { .get_current = get_current, .get_wanted = get_wanted, .bank_data = pak->bank_data, .context = source };
    return pak_io_write_banks(pak->port, pak->header, pak->banks, &banks, order, progress, message);
}

static void close_source (source_t *source) {
    if (source->wanted) {
        fclose(source->wanted);
    }
    if (source->current) {
        fclose(source->current);
    }
    free(source->wanted_data);
}

void virtual_pak_init (const char *storage_prefix) {
    ports_looked_at = 0;
    path_t *path = path_init(storage_prefix, SESSION_FILE);
    snprintf(session_path, sizeof(session_path), "%s", path_get(path));
    path_free(path);
    path = path_init(storage_prefix, MENU_DIR_VIRTUAL_PAKS);
    snprintf(backup_folder, sizeof(backup_folder), "%s", path_get(path));
    path_free(path);
    path = path_init(storage_prefix, MENU_DIR_METADATA);
    snprintf(metadata_path, sizeof(metadata_path), "%s", path_get(path));
    path_free(path);
}

void virtual_pak_use_folder (const char *path) {
    snprintf(root_path, sizeof(root_path), "%s", path);
}

/** Whether a virtual pak, or a pak that can't be read, is in one of the controllers. */
static bool virtual_pak_may_be_in (void) {
    pak_io_wait_for_pak();
    for (int port = 0; port < PORT_COUNT; port++) {
        uint8_t page[PAK_PAGE_SIZE];
        if (pak_io_is_present(port)
            && (pak_io_read(port, 0, 1, page, NULL, NULL) != PAK_OK || memcmp(page, MARKER_TEXT, sizeof(MARKER_TEXT)) == 0)) {
            return true;
        }
    }
    return false;
}

bool virtual_pak_is_pending (virtual_pak_entry_t *entry) {
    session_t session;
    session_load(&session);
    if (entry) {
        *entry = session.entry;
    }
    // In a damaged folder, a missing file can't be told from one that can't be read. That must not block all games.
    return session.active || (session.unreadable && virtual_pak_may_be_in());
}

bool virtual_pak_owns_label (const uint8_t *label) {
    if (memcmp(label, MARKER_TEXT, sizeof(MARKER_TEXT)) != 0) {
        return false;
    }
    session_t session;
    session_load(&session);
    return session.unreadable || (session.active && session.has_marker && memcmp(label, session.marker, PAK_LABEL_SIZE) == 0);
}

/**
 * Read the backup of the player's own pak once as a whole, before anything is done with it.
 * It can be of a pak that games would call broken, so it isn't checked like other files.
 */
static pak_err_t open_backup (const session_t *session, source_t *source, uint8_t first_page[PAK_PAGE_SIZE]) {
    safe_file_recover(session->backup_path);
    int64_t size = file_get_size((char *)session->backup_path);
    if (size < 0) {
        return PAK_ERR_FILE_READ;
    }
    if (size == 0 || size % PAK_BANK_SIZE != 0 || size > PAK_MAX_BANKS * PAK_BANK_SIZE) {
        return PAK_ERR_FILE_DAMAGED;
    }
    source->wanted_data = malloc(PAK_BANK_SIZE);
    if (!source->wanted_data) {
        return PAK_ERR_MEMORY;
    }
    source->wanted_path = session->backup_path;
    source->wanted = pak_banks_open(source->wanted_path);
    if (!source->wanted || !pak_banks_hash(source->wanted, size / PAK_BANK_SIZE, source->wanted_data, &source->wanted_hashes)
        || !read_first_page(session->backup_path, first_page)) {
        return PAK_ERR_FILE_READ;
    }
    char hash[sizeof(session->backup_hash)];
    hash_to_text(&source->wanted_hashes, hash, sizeof(hash));
    return session->backup_hash[0] && strcmp(hash, session->backup_hash) != 0 ? PAK_ERR_FILE_DAMAGED : PAK_OK;
}

static bool same_serial (const uint8_t *a, const uint8_t *b) {
    const uint8_t *serial_a = pak_image_serial(a);
    const uint8_t *serial_b = pak_image_serial(b);
    return serial_a && serial_b && memcmp(serial_a, serial_b, 24) == 0;
}

/** Older versions had no marker. Their paks can only be told apart by serial number. */
static bool is_old_session_pak (const session_t *session, const uint8_t *page, const uint8_t *backup) {
    uint8_t virtual_page[PAK_PAGE_SIZE];
    int banks;
    if (session->phase == PHASE_PUT_BACK && same_serial(page, backup)) {
        return true;
    }
    return check_virtual_pak(session->pak_path, virtual_page, &banks) == PAK_OK && same_serial(page, virtual_page);
}

typedef enum {
    PAK_IS_OTHER,
    PAK_IS_RESTORED,        // it has the player's own saves, but maybe not their first block
    PAK_IS_OURS,
    PAK_IS_OURS_WIPED,      // a game cleared the marker
} pak_owner_t;

static bool marker_was_wiped (const session_t *session, const uint8_t *page, const uint8_t *backup) {
    // Part of it is there if the power went while it was written again.
    for (int i = 0; i < PAK_LABEL_SIZE; i++) {
        if (page[i] != 0 && page[i] != session->marker[i]) {
            return false;
        }
    }
    uint8_t virtual_page[PAK_PAGE_SIZE];
    int banks;
    // With the same ID on both, this could be the player's own pak with newer saves.
    return check_virtual_pak(session->pak_path, virtual_page, &banks) == PAK_OK && same_serial(page, virtual_page) && !same_serial(page, backup);
}

static pak_err_t find_owner (const session_t *session, int port, const uint8_t *backup, uint8_t page[PAK_PAGE_SIZE], pak_owner_t *owner) {
    *owner = PAK_IS_OTHER;
    pak_err_t err = pak_io_read(port, 0, 1, page, NULL, NULL);
    if (err != PAK_OK) {
        return err;
    }
    if (session->has_marker ? memcmp(page, session->marker, PAK_LABEL_SIZE) == 0 : is_old_session_pak(session, page, backup)) {
        *owner = PAK_IS_OURS;
    } else if (memcmp(page + PAK_LABEL_SIZE, backup + PAK_LABEL_SIZE, PAK_PAGE_SIZE - PAK_LABEL_SIZE) == 0) {
        *owner = PAK_IS_RESTORED;
    } else if (session->has_marker && marker_was_wiped(session, page, backup)) {
        *owner = PAK_IS_OURS_WIPED;
    }
    return PAK_OK;
}

/** Emulators make files with four paks. The game had the first one, so keep that file for the others. */
static bool keep_other_paks (const char *path, int banks, time_t now) {
    if (file_get_size((char *)path) <= banks * PAK_BANK_SIZE) {
        return true;
    }
    char new_path[PAK_BACKUP_PATH_LENGTH];
    return pak_backup_new_path(NULL, "file with more paks", now, new_path) && file_rename(path, new_path);
}

/** Put what the game left on the pak on the card. */
static pak_err_t save_virtual_pak (const session_t *session, open_pak_t *pak, const source_t *source, pak_copy_t *copy, char damaged_path[PAK_BACKUP_PATH_LENGTH], time_t now, pak_progress_t progress) {
    uint8_t before[PAK_PAGE_SIZE] = {0};
    int before_banks = 0;
    pak_err_t err = check_virtual_pak(session->pak_path, before, &before_banks);
    bool has_before = err == PAK_OK;
    if (err != PAK_OK && err != PAK_ERR_FILE_DAMAGED && !file_is_missing(session->pak_path)) {
        return err;
    }

    *copy = (pak_copy_t) { .path = session->pak_path, .label = before, .banks = pak->contents->banks };
    bool is_broken = copy->banks == 0;
    if (is_broken) {
        // The game broke it. Keep the last good one, and this one next to the other backups.
        if (!pak_backup_new_path(NULL, "damaged by a game", now, damaged_path)) {
            return PAK_ERR_FILE_WRITE;
        }
        copy->path = damaged_path;
        copy->banks = pak->banks;
    }
    err = pak_copy_make(copy, pak, progress, "Reading the Controller Pak");
    copy->label = NULL;
    if (err != PAK_OK) {
        return err;
    }
    bool has_own_saves = pak_hashes_match(&copy->of_pak, &source->wanted_hashes);
    bool is_unchanged = !is_broken && has_before && copy->banks == before_banks && pak_banks_start(session->pak_path, &copy->of_file, pak->bank_data);
    if (has_own_saves || is_unchanged) {
        pak_copy_drop(copy);
        return PAK_OK;
    }
    if (!is_broken && has_before && !keep_other_paks(session->pak_path, before_banks, now)) {
        pak_copy_drop(copy);
        return PAK_ERR_FILE_WRITE;
    }
    // If the power goes here, safe_file_recover() finds the copy.
    return pak_copy_keep(copy) ? PAK_OK : PAK_ERR_FILE_WRITE;
}

/** Older versions believed an ID of several banks. Without banks to select, they read the only one again and again. */
static bool is_one_bank (const session_t *session, const uint8_t *backup_page, const pak_hashes_t *backup) {
    if (session->pak_banks > 0) {
        return session->pak_banks == 1;
    }
    if (backup->banks > 1 && pak_image_banks(backup_page) < 2) {
        return false;       // The banks were counted
    }
    for (int bank = 1; bank < backup->banks; bank++) {
        if (backup->of_bank[bank] != backup->of_bank[0]) {
            return false;
        }
    }
    return true;
}

static pak_err_t finish_with_pak (session_t *session, int port, pak_owner_t owner, const uint8_t *page, const uint8_t *backup_page, source_t *source, time_t now, pak_progress_t progress) {
    open_pak_t pak;
    pak_copy_t copy;
    char damaged_path[PAK_BACKUP_PATH_LENGTH];
    if (is_one_bank(session, backup_page, &source->wanted_hashes)) {
        source->wanted_hashes.banks = 1;
    }
    // The virtual pak that is on it now can name another number. Nothing is selected on a pak without banks, that would overwrite the marker.
    pak_detect_set_switching(port, source->wanted_hashes.banks > 1);
    pak_err_t err = open_pak_known(&pak, port, source->wanted_hashes.banks);
    if (err == PAK_OK && memcmp(pak.header, page, PAK_PAGE_SIZE) != 0) {
        err = PAK_ERR_CHANGED;
    }
    if (err == PAK_OK && owner == PAK_IS_RESTORED) {
        // Only the first block may be another one.
        copy = (pak_copy_t) { .label = backup_page, .banks = pak.banks };
        err = pak_copy_make(&copy, &pak, progress, "Reading the Controller Pak");
        if (err == PAK_OK && !pak_hashes_match(&copy.of_file, &source->wanted_hashes)) {
            err = PAK_ERR_CHANGED;
        }
        source->current_hashes = &copy.of_pak;
    }
    if (err == PAK_OK && owner == PAK_IS_OURS && session->phase != PHASE_PUT_BACK) {
        err = save_virtual_pak(session, &pak, source, &copy, damaged_path, now, progress);
        if (err == PAK_OK) {
            source->current = pak_banks_open(copy.path);
            source->current_label = pak.header;
            source->current_hashes = &copy.of_pak;
            // From here on the pak is a mix, which must not be saved again.
            session->phase = PHASE_PUT_BACK;
            err = session_save(session) ? PAK_OK : PAK_ERR_FILE_WRITE;
        }
    }
    if (err == PAK_OK) {
        err = write_pak(&pak, source, PAK_LABEL_LAST, progress, "Putting your saves back");
    }
    if (source->current) {
        fclose(source->current);
        source->current = NULL;
    }
    source->current_hashes = NULL;
    open_pak_close(&pak);
    if (err == PAK_OK) {
        err = session_end();
    }
    if (err == PAK_OK) {
        safe_file_remove(session->backup_path);
    }
    return err;
}

void virtual_pak_look_again (void) {
    ports_looked_at = 0;
}

/** This writes to paks that may have nothing to do with the session, so each one gets it once. Returns whether there was one. */
static bool select_first_banks (void) {
    bool selected = false;
    for (int port = 0; port < PORT_COUNT; port++) {
        uint8_t page[PAK_PAGE_SIZE];
        // With a marker in it, the first bank is selected, and the pak belongs to another card.
        if ((ports_looked_at & (1 << port)) || !pak_io_is_present(port) || pak_io_read(port, 0, 1, page, NULL, NULL) != PAK_OK
            || memcmp(page, MARKER_TEXT, sizeof(MARKER_TEXT)) == 0) {
            continue;
        }
        ports_looked_at |= 1 << port;
        pak_io_select_first_bank(port);
        selected = true;
    }
    return selected;
}

pak_err_t virtual_pak_finish (time_t now, pak_progress_t progress) {
    session_t session;
    session_load(&session);
    if (session.unreadable) {
        return PAK_ERR_FILE_READ;
    }
    if (!session.active) {
        return PAK_OK;
    }

    source_t source = { 0 };
    uint8_t backup_page[PAK_PAGE_SIZE];
    pak_err_t err = open_backup(&session, &source, backup_page);
    if (err != PAK_OK) {
        close_source(&source);
        return err;
    }

    // A pak that was moved to another controller is still the same pak. Look for the marker first,
    // because a copy of the player's own pak may be in another controller, or one of the virtual pak. Then do it all again with the first bank,
    // because a game, or a reset while the menu was reading, can leave another one selected.
    pak_err_t result = PAK_ERR_MISSING;
    static const pak_owner_t order[] = { PAK_IS_OURS, PAK_IS_RESTORED, PAK_IS_OURS_WIPED };
    const int kinds = sizeof(order) / sizeof(order[0]);
    int rounds = session.pak_banks == 1 ? kinds : 2 * kinds;
    for (int i = 0; i < rounds * PORT_COUNT; i++) {
        int port = i % PORT_COUNT;
        if (i == kinds * PORT_COUNT && !select_first_banks()) {
            break;
        }
        pak_owner_t owner;
        uint8_t page[PAK_PAGE_SIZE];
        if (!pak_io_is_present(port)) {
            continue;
        }
        err = find_owner(&session, port, backup_page, page, &owner);
        if (err == PAK_OK && owner == order[i / PORT_COUNT % kinds]) {
            if (owner == PAK_IS_OURS_WIPED) {
                // From here on a power cut has to find it again.
                err = pak_io_write_label(port, session.marker);
                if (err != PAK_OK) {
                    result = err;
                    break;
                }
                memcpy(page, session.marker, PAK_LABEL_SIZE);
                owner = PAK_IS_OURS;
            }
            err = finish_with_pak(&session, port, owner, page, backup_page, &source, now, progress);
            if (owner == PAK_IS_OURS || err != PAK_ERR_CHANGED) {
                result = err;
                break;
            }
        }
        if (err != PAK_ERR_MISSING && result != PAK_ERR_READ) {
            result = err == PAK_ERR_READ ? PAK_ERR_READ : PAK_ERR_OTHER_PAK;
        }
    }
    close_source(&source);
    return result;
}

/** The next virtual pak would write over the backup of the player's own pak. Sets `path` to the new place, if there was one. */
static pak_err_t move_backup_aside (const char *backup_path, time_t now, char *path, size_t path_length) {
    path[0] = '\0';
    safe_file_recover(backup_path);
    if (file_is_missing(backup_path)) {
        return PAK_OK;
    }
    int banks;
    char new_path[PAK_BACKUP_PATH_LENGTH];
    // Only for a better name. A file that can't be read is moved too, or it would block every game.
    pak_contents_t *contents = malloc(sizeof(*contents));
    if (contents) {
        pak_file_check(backup_path, contents, &banks);
    }
    bool named = pak_backup_new_path(contents, "own saves", now, new_path);
    free(contents);
    if (!named || !file_rename(backup_path, new_path)) {
        return PAK_ERR_FILE_WRITE;
    }
    snprintf(path, path_length, "%s", new_path);
    return PAK_OK;
}

pak_err_t virtual_pak_give_up (time_t now, char *path, size_t path_length) {
    session_t session;
    session_load(&session);
    path[0] = '\0';
    if (!session.active && !session.unreadable) {
        return PAK_OK;
    }
    pak_err_t err = move_backup_aside(session.backup_path, now, path, path_length);
    return err == PAK_OK ? session_end() : err;
}

static bool make_entry (menu_t *menu, virtual_pak_entry_t *entry) {
    const rom_info_t *rom_info = &menu->load.rom_info;
    memset(entry, 0, sizeof(*entry));
    entry->number = rom_info->settings.virtual_pak_slot;
    if (!rom_info_get_stable_id(rom_info, entry->game_id, sizeof(entry->game_id)) &&
        !rom_info_get_stable_id_for_path(path_get(menu->load.rom_path), entry->game_id, sizeof(entry->game_id))) {
        return false;
    }
    if (rom_info->metadata.name[0]) {
        snprintf(entry->title, sizeof(entry->title), "%s", rom_info->metadata.name);
    } else {
        snprintf(entry->title, sizeof(entry->title), "%s", file_basename(path_get(menu->load.rom_path)));
        char *extension = strrchr(entry->title, '.');
        if (extension) {
            *extension = '\0';
        }
    }
    return true;
}

void virtual_pak_get_path (const virtual_pak_entry_t *entry, char *path, size_t path_length) {
    snprintf(path, path_length, "%s/%s/slot%02u.pak", root_path, entry->game_id, entry->number);
}

static void get_title_path (const char *game_id, char *path, size_t path_length) {
    snprintf(path, path_length, "%s/%s/%s", root_path, game_id, TITLE_FILE);
}

/** Older versions didn't save titles. The metadata folder has the names of most games, by game code. */
static bool load_metadata_title (const char *game_id, char *title, size_t title_length) {
    char path[512];
    snprintf(path, sizeof(path), "%s/%c/%c/%c/%c/metadata.ini", metadata_path, game_id[0], game_id[1], game_id[2], game_id[3]);
    FILE *f = fopen(path, "rb");
    if (!f) {
        return false;
    }
    char line[256];
    char name[sizeof(line)];
    bool found = false;
    while (!found && fgets(line, sizeof(line), f)) {
        found = text_scan(line, " name = %255[^\r\n]", name) == 1;
    }
    fclose(f);
    if (found) {
        snprintf(title, title_length, "%s", name);
    }
    return found;
}

static bool load_saved_title (const char *game_id, char *title, size_t title_length) {
    char path[512];
    get_title_path(game_id, path, sizeof(path));
    FILE *f = fopen(path, "rb");
    if (!f) {
        return false;
    }
    size_t length = fread(title, 1, title_length - 1, f);
    fclose(f);
    title[length] = '\0';
    return length > 0;
}

/** Most games call their save like the game. */
static bool load_note_title (const virtual_pak_entry_t *entry, char *title, size_t title_length) {
    char path[512];
    int banks;
    pak_contents_t contents;
    virtual_pak_get_path(entry, path, sizeof(path));
    bool found = pak_file_check(path, &contents, &banks) == PAK_OK && contents.count > 0 && contents.notes[0].name[0];
    if (found) {
        snprintf(title, title_length, "%s", contents.notes[0].name);
    }
    return found;
}

static void load_title (virtual_pak_entry_t *entry, virtual_pak_find_title_t find_title) {
    char *title = entry->title;
    size_t size = sizeof(entry->title);
    if (!load_saved_title(entry->game_id, title, size) && !(find_title && find_title(entry->game_id, title, size))
        && (strlen(entry->game_id) < 4 || !load_metadata_title(entry->game_id, title, size)) && !load_note_title(entry, title, size)) {
        snprintf(title, size, "Unknown game (%.4s)", entry->game_id);     // The code on the cartridge
    }
}

static void save_title (const virtual_pak_entry_t *entry) {
    char saved[VIRTUAL_PAK_TITLE_LENGTH];
    if (!load_saved_title(entry->game_id, saved, sizeof(saved)) || strcmp(saved, entry->title) != 0) {
        char path[512];
        get_title_path(entry->game_id, path, sizeof(path));
        // Only the list shows it, so a failure doesn't matter.
        pak_file_save(path, (const uint8_t *)entry->title, strlen(entry->title));
    }
}

/** Make a virtual pak if there is none yet. */
static pak_err_t make_virtual_pak (const session_t *session) {
    safe_file_recover(session->pak_path);
    if (!file_is_missing(session->pak_path)) {
        return PAK_OK;
    }

    char directory[512];
    snprintf(directory, sizeof(directory), "%s/%s", root_path, session->entry.game_id);
    uint8_t *data = calloc(1, PAK_BANK_SIZE);
    if (!data) {
        return PAK_ERR_MEMORY;
    }
    uint8_t serial[24];
    pak_new_serial(serial);
    pak_image_format(data, 1, serial);
    pak_err_t err = directory_create(directory) ? PAK_ERR_FILE_WRITE : pak_file_save(session->pak_path, data, PAK_BANK_SIZE);
    free(data);
    return err;
}

/** Read the virtual pak once as a whole, before anything is done with the real one. */
static pak_err_t open_virtual_pak (const session_t *session, source_t *source) {
    uint8_t first_page[PAK_PAGE_SIZE];
    int banks;
    pak_err_t err = check_virtual_pak(session->pak_path, first_page, &banks);
    if (err != PAK_OK) {
        return err;
    }
    source->wanted_data = malloc(PAK_BANK_SIZE);
    if (!source->wanted_data) {
        return PAK_ERR_MEMORY;
    }
    source->wanted_path = session->pak_path;
    source->wanted = pak_banks_open(source->wanted_path);
    return source->wanted && pak_banks_hash(source->wanted, banks, source->wanted_data, &source->wanted_hashes) ? PAK_OK : PAK_ERR_FILE_READ;
}

/** Copy the player's own pak to the card, and start a session. */
static pak_err_t back_up_own_pak (session_t *session, open_pak_t *pak, pak_copy_t *copy, time_t now, pak_progress_t progress) {
    // A backup that still exists was never put back, so it is the only copy of someone's saves.
    char path[PAK_BACKUP_PATH_LENGTH];
    pak_err_t err = move_backup_aside(session->backup_path, now, path, sizeof(path));
    if (err == PAK_OK) {
        err = pak_copy_make(copy, pak, progress, "Saving what is on your pak");
    }
    if (err != PAK_OK) {
        return err;
    }
    if (!pak_copy_keep(copy)) {
        return PAK_ERR_FILE_WRITE;
    }

    hash_to_text(&copy->of_file, session->backup_hash, sizeof(session->backup_hash));
    memcpy(session->marker, MARKER_TEXT, sizeof(MARKER_TEXT));
    uint8_t random[24];
    pak_new_serial(random);
    memcpy(session->marker + sizeof(MARKER_TEXT), random, PAK_LABEL_SIZE - sizeof(MARKER_TEXT));
    session->has_marker = true;
    session->phase = PHASE_PUT_BACK;
    session->active = true;
    // Saved before the pak changes, so a power cut from here on is noticed.
    return session_save(session) ? PAK_OK : PAK_ERR_FILE_WRITE;
}

static pak_err_t put_on_pak (session_t *session, source_t *source, time_t now, pak_progress_t progress) {
    open_pak_t pak;
    pak_copy_t copy = { .path = session->backup_path };
    bool pak_may_have_changed = false;
    pak_err_t err = open_pak_find(&pak, PORT, source->wanted_hashes.banks);
    if (err == PAK_OK) {
        copy.banks = pak.banks;
        session->pak_banks = pak.counted;
        err = back_up_own_pak(session, &pak, &copy, now, progress);
    }
    if (err == PAK_OK) {
        pak_may_have_changed = true;
        source->wanted_label = session->marker;
        source->current = pak_banks_open(session->backup_path);
        source->current_hashes = &copy.of_pak;
        err = write_pak(&pak, source, PAK_LABEL_FIRST, progress, "Loading the virtual pak");
    }
    if (err == PAK_OK) {
        session->phase = PHASE_IN_GAME;
        err = session_save(session) ? PAK_OK : PAK_ERR_FILE_WRITE;
    }
    open_pak_close(&pak);
    close_source(source);
    if (err != PAK_OK && pak_may_have_changed && virtual_pak_finish(0, progress) == PAK_OK && err == PAK_ERR_FILE_LOST) {
        err = PAK_ERR_FILE_READ;    // The player's own saves are back
    }
    return err;
}

pak_err_t virtual_pak_finish_before_launch (time_t now, pak_progress_t progress) {
    if (!virtual_pak_is_pending(NULL)) {
        return PAK_OK;
    }
    pak_io_wait_for_pak();
    pak_err_t err = virtual_pak_finish(now, progress);
    return err == PAK_ERR_MISSING || err == PAK_ERR_OTHER_PAK ? PAK_OK : err;
}

pak_err_t virtual_pak_prepare_launch (menu_t *menu, pak_progress_t progress) {
    if (!menu->load.rom_path) {
        return PAK_OK;
    }

    // Without this, the next game would save on a pak that still belongs to the last one.
    pak_err_t err = virtual_pak_finish_before_launch(menu->current_time, progress);
    if (err != PAK_OK || !menu->load.rom_info.features.controller_pak || !menu->load.rom_info.settings.virtual_pak_enabled) {
        return err;
    }
    session_t last;
    session_load(&last);
    if (last.unreadable) {
        return PAK_ERR_FILE_READ;       // The backup on the card may still belong to another pak
    }
    if (last.active) {
        return PAK_ERR_WAITING;
    }

    pak_io_wait_for_pak();
    if (!pak_io_is_present(PORT)) {
        return PAK_ERR_NEEDS_PAK;
    }

    session_t session = {0};
    if (!make_entry(menu, &session.entry)) {
        return PAK_ERR_FILE_READ;
    }
    virtual_pak_get_path(&session.entry, session.pak_path, sizeof(session.pak_path));
    snprintf(session.backup_path, sizeof(session.backup_path), "%s/%s", backup_folder, BACKUP_FILE);
    if (directory_create(backup_folder)) {
        return PAK_ERR_FILE_WRITE;
    }

    source_t source = { 0 };
    err = make_virtual_pak(&session);
    if (err == PAK_OK) {
        err = open_virtual_pak(&session, &source);
    }
    if (err != PAK_OK) {
        close_source(&source);
        return err;
    }
    save_title(&session.entry);
    return put_on_pak(&session, &source, menu->current_time, progress);
}

void virtual_pak_describe (menu_t *menu, char *out, size_t out_len) {
    if (!menu->load.rom_info.features.controller_pak) {
        snprintf(out, out_len, "Not used by this game");
    } else if (!menu->load.rom_info.settings.virtual_pak_enabled) {
        snprintf(out, out_len, "Your own pak");
    } else {
        snprintf(out, out_len, "Virtual pak %u (needs a real Controller Pak in controller 1)", (unsigned)menu->load.rom_info.settings.virtual_pak_slot);
    }
}

static int compare_entries (const void *a, const void *b) {
    const virtual_pak_entry_t *first = a;
    const virtual_pak_entry_t *second = b;
    int order = strcasecmp(first->title, second->title);
    order = order ? order : strcmp(first->game_id, second->game_id);
    return order ? order : first->number - second->number;
}

typedef struct {
    virtual_pak_entry_t *entries;
    int count;
    int capacity;
} entry_list_t;

static bool entry_list_add (entry_list_t *list, const virtual_pak_entry_t *entry) {
    if (list->count == list->capacity) {
        int capacity = list->capacity ? list->capacity * 2 : 16;
        virtual_pak_entry_t *larger = realloc(list->entries, capacity * sizeof(virtual_pak_entry_t));
        if (!larger) {
            return false;
        }
        list->entries = larger;
        list->capacity = capacity;
    }
    list->entries[list->count++] = *entry;
    return true;
}

static bool find_games (entry_list_t *games) {
    bool ok = true;
    directory_t directory;
    directory_result_t result = directory_first(&directory, root_path);
    for (; ok && result == DIRECTORY_MORE; result = directory_next(&directory)) {
        if (directory.is_directory && strlen(directory.name) < ROM_STABLE_ID_LENGTH) {
            virtual_pak_entry_t game = {0};
            strcpy(game.game_id, directory.name);
            ok = entry_list_add(games, &game);
        }
    }
    directory_close(&directory);
    return ok && (result != DIRECTORY_ERROR || directory.is_damaged);    // The menu tells about a damaged folder
}

/** Add the virtual paks of a game. */
static bool find_paks (entry_list_t *paks, virtual_pak_entry_t game, virtual_pak_find_title_t find_title) {
    for (int number = 1; number <= VIRTUAL_PAK_COUNT; number++) {
        char path[512];
        game.number = number;
        virtual_pak_get_path(&game, path, sizeof(path));
        safe_file_recover(path);
        if (file_is_missing(path)) {
            continue;
        }
        if (!game.title[0]) {
            load_title(&game, find_title);
        }
        if (!entry_list_add(paks, &game)) {
            return false;
        }
    }
    return true;
}

int virtual_pak_list (virtual_pak_entry_t **entries, virtual_pak_find_title_t find_title, pak_progress_t progress) {
    entry_list_t games = {0};
    entry_list_t paks = {0};
    bool ok = find_games(&games);
    for (int i = 0; ok && i < games.count; i++) {
        sound_poll_if_low();
        if (progress) {
            progress((float)i / games.count, "Looking for virtual paks");
        }
        ok = find_paks(&paks, games.entries[i], find_title);
    }
    free(games.entries);
    if (!ok) {
        free(paks.entries);
        *entries = NULL;
        return -1;
    }
    if (paks.count > 0) {
        qsort(paks.entries, paks.count, sizeof(virtual_pak_entry_t), compare_entries);
    }
    *entries = paks.entries;
    return paks.count;
}

bool virtual_pak_delete (const virtual_pak_entry_t *entry) {
    char path[512];
    virtual_pak_get_path(entry, path, sizeof(path));
    safe_file_remove(path);
    return file_is_missing(path);
}

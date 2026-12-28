/**
 * @file auto_ram.c
 * @brief Presses the buttons in a game and writes down what happens
 * @ingroup suspend
 *
 * auto_next runs in the interrupt after each controller transfer, before the exception handler of the panel looks at the buttons.
 * The panel and state.c call the rest. That must not change anything in here, because state.c compares the memory of the game.
 */

#include "auto.h"
#include "suspend/resident/cart.h"
#include "suspend/resident/hardware.h"
#include "suspend/resident/state_format.h"

#define REGISTER(address)       ((io32_t *) (address))
#define STATUS_CART(member)     (AUTO_STATUS_ADDRESS + offsetof(auto_status_t, member))

#define READ_BUTTONS            (0xFF010401)
#define NO_CONTROLLER           (0x00008000)    // In the same word
#define PAK_READ                (0xFF030002)    // Without the length of the answer, which has the errors
#define PAK_WRITE               (0xFF230003)
#define PAK_MASK                (0xFFFF00FF)
#define BUTTON_UNUSED           (0x00400000)    // Set before the answer is there
#define STICK_LIMIT             (20)
#define OPEN_BUTTONS            (0x3010)        // Z, Start and R
#define ADDRESS_ADDED           (0x38)          // By a console, during the transfer

#define TICKS_PER_TIME          (10 * TICKS_PER_MS)
#define TAP_TICKS               (500 * TICKS_PER_MS)
#define TAP_HELD_TICKS          (100 * TICKS_PER_MS)

// Reads of the controller in the panel, 16 ms each
#define ROW_READS               (30)
#define PRESS_READS             (4)
#define LEAVE_READS             (300)           // The panel could not do it

// A game can show nothing between two scenes. Then the step comes again, for a second look.
#define ONE_COLOR               (1u << 31)      // In auto_status_t.opened
#define LOOKS_MAX               (5)
#define PAUSE_TICKS             (1000 * TICKS_PER_MS)

#define AI_STATUS               REGISTER(0x0450000C)
#define AI_BUSY                 (1 << 30)
#define AI_FULL                 (1u << 31)
#define AI_LEFT                 REGISTER(0x04500004)
#define VI_REGISTERS            ((io32_t *) (0x04400000))
#define MEMORY_MASK             (0x007FFFFF)
#define PICTURE_LINES           (240)

void auto_entry(void);
static uint32_t panel_buttons(uint32_t reads);
static void note(uint32_t what, uint32_t a, uint32_t b, uint32_t writable);
static uint32_t picture(void);
static void opened(void);
static void sum_memory(void);
static void sum_rest(void);

__attribute__((section(".auto_start"))) auto_ram_t auto_ram = {
    .magic = AUTO_RAM_MAGIC,
    .step_entry = auto_entry,
    .buttons = panel_buttons,
    .note = note,
    .picture = picture,
    .opened = opened,
    .sum_memory = sum_memory,
    .sum_rest = sum_rest,
};


/** Reads the memory of the SC64 between two transfers of the game. Changes nothing that the game could notice. */
static bool read_opened (uint32_t *value) {
    if (cpu_io_read(&PI->SR) & (PI_SR_DMA_BUSY | PI_SR_IO_BUSY)) {
        return false;
    }
    uint32_t address = cpu_io_read(&PI->PADDR);
    *value = cpu_io_read(REGISTER(STATUS_CART(opened)));
    cpu_io_write(&PI->PADDR, address);
    return true;
}

static void go_to_next_step (void) {
    auto_ram.step++;
    auto_ram.elapsed = 0;
    auto_ram.knows_opened = false;
    auto_ram.looks = 0;
}

/** The answer that the game gets. Without steps nothing is pressed. */
static uint32_t get_answer (uint32_t ticks_since_last) {
    if (auto_ram.step >= auto_ram.steps) {
        return 0;
    }
    if (auto_ram.pause) {
        auto_ram.pause -= (ticks_since_last < auto_ram.pause) ? ticks_since_last : auto_ram.pause;
        return 0;
    }
    const auto_step_t *step = &auto_ram.list[auto_ram.step];
    auto_ram.elapsed += ticks_since_last;
    bool is_over = auto_ram.elapsed / TICKS_PER_TIME >= step->time;
    uint32_t answer = ((uint32_t) (step->buttons) << 16) | ((uint8_t) (step->x) << 8) | (uint8_t) (step->y);

    if (step->kind == AUTO_OPEN) {
        uint32_t value;
        bool has_opened = false;
        if (read_opened(&value)) {
            has_opened = auto_ram.knows_opened && (value != auto_ram.opened_before);
            if (!auto_ram.knows_opened) {
                auto_ram.opened_before = value;
                auto_ram.knows_opened = true;
            }
        }
        if (has_opened && (value & ONE_COLOR) && (auto_ram.looks < LOOKS_MAX)) {
            auto_ram.looks++;
            auto_ram.pause = PAUSE_TICKS;
            auto_ram.elapsed = 0;
            auto_ram.knows_opened = false;
            return 0;
        }
        answer = (auto_ram.knows_opened && !has_opened) ? ((uint32_t) (OPEN_BUTTONS) << 16) : 0;
        auto_ram.counts.missed += is_over && !has_opened;
        is_over = is_over || has_opened;
        answer = is_over ? 0 : answer;
    } else if (step->kind == AUTO_WAIT_VALUE) {
        // What the CPU has in its cache is newer
        bool is_there = (*(volatile uint32_t *) (step->address) & step->mask) == step->value;
        answer = (auto_ram.elapsed % TAP_TICKS < TAP_HELD_TICKS) ? answer : 0;
        auto_ram.counts.missed += is_over && !is_there;
        is_over = is_over || is_there;
        answer = is_over ? 0 : answer;
    }
    if (is_over) {
        go_to_next_step();
    }
    return answer;
}

static bool is_for_pak (uint32_t address) {
    uint32_t command = cpu_io_read(REGISTER(address)) & PAK_MASK;
    return (command == PAK_READ) || (command == PAK_WRITE);
}

/** Returns where the exception handler goes on. */
uint32_t auto_next (void) {
    uint32_t address = cpu_io_read(REGISTER(0x04800000)) & MEMORY_MASK;
    if (is_for_pak(address) || ((address >= ADDRESS_ADDED) && is_for_pak(address - ADDRESS_ADDED))) {
        // There may be a pak with real saves in the controller. Never press anything again.
        auto_ram.steps = 0;
        auto_ram.counts.missed |= AUTO_MISSED_PAK;
    }
    if (cpu_io_read(REGISTER(address)) >> 16 != (READ_BUTTONS >> 16)) {
        address -= ADDRESS_ADDED;
    }
    uint32_t command = cpu_io_read(REGISTER(address));
    uint32_t answer = cpu_io_read(REGISTER(address + sizeof(uint32_t)));
    if (command == (READ_BUTTONS | NO_CONTROLLER)) {
        auto_ram.counts.no_answers++;
    }
    if ((command != READ_BUTTONS) || (answer & BUTTON_UNUSED)) {
        return auto_ram.stub_address;
    }

    uint32_t now = ticks();
    uint32_t since = auto_ram.counts.reads ? now - auto_ram.last_ticks : 0;
    since = (since > TICKS_PER_MS * 1000) ? 0 : since;      // The game set its clock
    auto_ram.last_ticks = now;
    auto_ram.counts.reads++;
    int8_t x = answer >> 8, y = answer;
    // The exception handler can come twice for one transfer, and then finds what is already changed
    bool is_ours = answer && (answer == auto_ram.last_answer);
    if (!is_ours && ((answer >> 16) || (x > STICK_LIMIT) || (x < -STICK_LIMIT) || (y > STICK_LIMIT) || (y < -STICK_LIMIT))) {
        auto_ram.counts.real_buttons |= answer | 1;
    }
    uint32_t shown = cpu_io_read(&VI_REGISTERS[1]);
    uint32_t distance = shown - auto_ram.last_picture;
    if ((distance > 0x2000) && (distance < (uint32_t) (-0x2000))) {     // Not only the other lines of the same one
        auto_ram.counts.pictures++;
        auto_ram.last_picture = shown;
    }
    uint32_t sound = cpu_io_read(AI_STATUS);
    auto_ram.counts.silent += !(sound & AI_BUSY);
    auto_ram.sound[auto_ram.counts.reads % AUTO_SOUND_READS] = (sound & AI_FULL) | cpu_io_read(AI_LEFT);

    auto_ram.last_answer = get_answer(since);
    cpu_io_write(REGISTER(address + sizeof(uint32_t)), auto_ram.last_answer);
    return auto_ram.stub_address;
}

/** For controller_read() of the panel. */
static uint32_t panel_buttons (uint32_t reads) {
    const auto_step_t *step = &auto_ram.list[auto_ram.step];
    uint32_t rows = (step->kind == AUTO_OPEN && auto_ram.step < auto_ram.steps) ? step->choice : AUTO_CONTINUE;
    if ((auto_ram.looks < LOOKS_MAX) && (cart_read(STATUS_CART(opened)) & ONE_COLOR)) {
        rows = AUTO_CONTINUE;
    }
    if (reads >= LEAVE_READS) {
        return (reads < LEAVE_READS + PRESS_READS) ? (1 << 14) : 0;     // B
    }
    if ((reads % ROW_READS) >= PRESS_READS || reads < ROW_READS) {
        return 0;
    }
    uint32_t press = reads / ROW_READS - 1;
    return (press < rows) ? (1 << 10) : (press == rows) ? (1 << 15) : 0;    // Down, A
}

static uint32_t count_changed_pattern (void) {
    uint32_t changed = 0;
    for (uint32_t address = AUTO_RAM_ADDRESS + AUTO_RAM_SIZE; address < AUTO_RAM_END; address += sizeof(uint32_t)) {
        changed += *(uint32_t *) (address) != (AUTO_PATTERN | (address & 0xFFFF));
    }
    return changed;
}

static auto_sound_t get_sound (void) {
    auto_sound_t sound = { .reads = (auto_ram.counts.reads < AUTO_SOUND_READS) ? auto_ram.counts.reads : AUTO_SOUND_READS };
    for (size_t i = 0; i < AUTO_SOUND_READS; i++) {
        uint32_t left = auto_ram.sound[i] & ~AI_FULL;
        sound.bytes += left;
        sound.waiting += auto_ram.sound[i] >> 31;
        sound.longest = (left > sound.longest) ? left : sound.longest;
    }
    return sound;
}

/** Leaves the memory of the SC64 writable or not. */
static void note (uint32_t what, uint32_t a, uint32_t b, uint32_t writable) {
    uint32_t number = cart_read(STATUS_CART(notes));
    if ((number >= AUTO_NOTES_MAX) || (!writable && !cart_set_writable(true))) {
        return;
    }
    const auto_sound_t sound = get_sound();
    const uint32_t words[] = {
        0, what, ticks(), a, b, auto_ram.step,
        auto_ram.counts.reads, auto_ram.counts.no_answers, auto_ram.counts.real_buttons, auto_ram.counts.pictures, auto_ram.counts.silent, auto_ram.counts.missed,
        count_changed_pattern(),
        cpu_io_read(&VI_REGISTERS[0]), cpu_io_read(&VI_REGISTERS[1]), cpu_io_read(&VI_REGISTERS[2]),
        sound.bytes, sound.waiting, sound.longest, sound.reads,
    };
    _Static_assert(sizeof(words) == sizeof(auto_note_t), "words");
    uint32_t address = AUTO_NOTES_ADDRESS + number * sizeof(auto_note_t);
    for (size_t i = 1; i < sizeof(words) / sizeof(words[0]); i++) {
        cart_write(address + i * sizeof(uint32_t), words[i]);
    }
    if (what == AUTO_GAVE_UP) {
        static const uint32_t looked_at[] = { 0x04300008, 0x0430000C, 0x04040010, 0x0410000C, 0x04800018, 0x04600010 };
        for (size_t i = 0; i < sizeof(looked_at) / sizeof(looked_at[0]); i++) {
            cart_write(AUTO_SUMS_ADDRESS + 0x1000 + i * sizeof(uint32_t), cpu_io_read(REGISTER(looked_at[i])));
        }
    }
    cart_write(address, number + 1);
    cart_write(STATUS_CART(notes), number + 1);
    if (!writable) {
        cart_set_writable(false);
    }
}

/** Copies what is on the screen, with the first line at the start. The SC64 has to be writable. Returns which picture it is. */
static uint32_t picture (void) {
    uint32_t start = cpu_io_read(&VI_REGISTERS[1]) & MEMORY_MASK & ~7;
    uint32_t number = cart_read(STATUS_CART(notes)) % AUTO_PICTURES;
    uint32_t size = AUTO_PICTURE_SIZE;
    if (size > PHYSICAL_ADDRESS(PANEL_ADDRESS) - start) {
        return ~0;
    }
    return cart_store(start, AUTO_PICTURES_ADDRESS + number * AUTO_PICTURE_SIZE, size) ? number : (uint32_t) (~0);
}

/** Looks at the memory that the VI shows, before the panel draws. */
static bool is_one_color (void) {
    uint32_t start = cpu_io_read(&VI_REGISTERS[1]) & MEMORY_MASK & ~7;
    uint32_t pixel_size = ((cpu_io_read(&VI_REGISTERS[0]) & 3) == 3) ? 4 : 2;
    uint32_t end = start + (cpu_io_read(&VI_REGISTERS[2]) & 0xFFF) * PICTURE_LINES * pixel_size;
    if (end > PHYSICAL_ADDRESS(PANEL_ADDRESS)) {
        return false;
    }
    uint32_t first = cpu_io_read(REGISTER(start));
    for (uint32_t address = start; address < end; address += sizeof(uint32_t)) {
        if (cpu_io_read(REGISTER(address)) != first) {
            return false;
        }
    }
    return true;
}

static void opened (void) {
    bool one_color = is_one_color();
    note(AUTO_OPENED, picture(), one_color, true);
    uint32_t count = (cart_read(STATUS_CART(opened)) + 1) & ~ONE_COLOR;
    cart_write(STATUS_CART(opened), count | (one_color ? ONE_COLOR : 0));
}

static bool is_code_of_panel (uint32_t address) {
    return ((address >= STUB_ADDRESS) && (address < STUB_ADDRESS + STUB_MAX_SIZE))
        || ((address >= TRANSFER_ADDRESS) && (address < TRANSFER_ADDRESS + TRANSFER_MAX_SIZE));
}

static void store_sum (uint32_t number, state_checksum_t sum) {
    cart_write(AUTO_SUMS_ADDRESS + number * sizeof(sum), sum.sum);
    cart_write(AUTO_SUMS_ADDRESS + number * sizeof(sum) + sizeof(uint32_t), sum.sum_of_sums);
}

/** The SC64 has to be writable. Of the memory as the CPU sees it, without the variables of the exception handler and without what sum_rest() adds. */
static void sum_memory (void) {
    for (uint32_t i = 0; i < AUTO_SUMS - 2; i++) {
        state_checksum_t sum = { 0, 0 };
        uint32_t start = 0x80000000 + i * AUTO_SUM_SIZE, end = start + AUTO_SUM_SIZE;
        end = (end > SCRATCH_ADDRESS) ? SCRATCH_ADDRESS : end;
        for (uint32_t address = start; address < end; address += sizeof(uint32_t)) {
            uint32_t word = is_code_of_panel(address) ? 0 : *(uint32_t *) (address);
            state_checksum_add(&sum, &word, sizeof(word));
        }
        store_sum(i, sum);
    }
}

/** SCRATCH_ADDRESS, and what comes back to PANEL_ADDRESS from the buffer of the SC64 when the panel closes. */
static void sum_rest (void) {
    state_checksum_t scratch = { 0, 0 }, panel = { 0, 0 };
    state_checksum_add(&scratch, (const uint32_t *) (SCRATCH_ADDRESS), SCRATCH_SIZE);
    for (uint32_t offset = 0; offset < PANEL_SIZE; offset += sizeof(uint32_t)) {
        uint32_t word = cart_read(SC64_BUFFER_ADDRESS + offset);
        state_checksum_add(&panel, &word, sizeof(word));
    }
    store_sum(AUTO_SUMS - 2, scratch);
    store_sum(AUTO_SUMS - 1, panel);
}

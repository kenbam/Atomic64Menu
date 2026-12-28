"""Reads what the test wrote down, and compares."""
import itertools
import struct
import zlib

import plan

# src/suspend/resident/state_format.h
HEADER_SIZE, MEMORY_OFFSET, MEMORY_SIZE = 0x1000, 0x3000, 0x800000
STATE_SIZE = MEMORY_OFFSET + MEMORY_SIZE
STATE_MAGIC = b'N64S'
WORDS = ['status', 'epc', 'count', 'compare', 'watch', 'entry_hi', 'wired', 'fpu_status', 'vector', 'pi_dram_addr', 'pi_cart_addr', 'si_dram_addr',
         'mi_mask', 'sp_status', 'sp_pc', 'dpc_status', 'dpc_start', 'dpc_end', 'dpc_current', *(f'vi{i}' for i in range(14)), 'ai_dacrate',
         'sound_left0', 'sound_left1', 'sound_interrupt', *(f'tlb{i}.{part}' for i in range(32) for part in ('mask', 'hi', 'lo0', 'lo1'))]
BODY_SUM_OFFSET = 36 + 76
WORDS_OFFSET = BODY_SUM_OFFSET + 8 + 8 + 4
LONG_WORDS = [*(f'r{i}' for i in range(32)), 't0', 't1', 't2', *(f'f{i}' for i in range(32))]
LONG_OFFSET = (WORDS_OFFSET + 4 * len(WORDS) + 7) & ~7
HEADER_SUM_OFFSET = LONG_OFFSET + 8 * len(LONG_WORDS)
SCRATCH, PANEL = 0x7FA000, 0x7FE000
CODE = [(0x190, 0x300), (0x360, 0x3F0)]
SUM_SIZE = 0x20000


def get_words(data):
    return struct.unpack(f'>{len(data) // 4}I', data)


def checksum(data, before=(0, 0)):
    total, total_of_sums = before
    sums = list(itertools.accumulate(get_words(data), lambda total, word: total + word + 1, initial=total))
    return sums[-1] & 0xFFFFFFFF, (total_of_sums + sum(sums[1:])) & 0xFFFFFFFF


def get_registers(header):
    values = dict(zip(WORDS, struct.unpack_from(f'>{len(WORDS)}I', header, WORDS_OFFSET)))
    values.update(zip(LONG_WORDS, struct.unpack_from(f'>{len(LONG_WORDS)}Q', header, LONG_OFFSET)))
    return values


class Note:
    def __init__(self, data):
        (self.number, self.what, self.ticks, self.a, self.b, self.step, self.reads, self.no_answers, self.real_buttons, self.pictures, self.silent,
         self.missed, self.pattern, *self.vi, played, waiting, longest, reads) = struct.unpack('>20I', data)
        # Bytes of sound ahead of the game, on average. The length of a waiting buffer can't be read, so it counts as the longest one.
        self.buffer = longest
        self.ahead = (played + waiting * longest) / reads if reads else 0

    def __str__(self):
        text = f'{self.number:3} {plan.KINDS.get(self.what, self.what)} ({self.a:X}, {self.b:X})'
        if self.what >= 10:
            text += f', step {self.step}, {self.reads} reads, {self.pictures} pictures, {self.silent} silent, {self.ahead:.0f} of {self.buffer} bytes ahead'
        return text


class Evidence:
    """All of one session."""
    def __init__(self, console, number):
        self.console, self.id, self.notes = console, number, []

    def read_status(self):
        names = ('magic', 'id', 'boots', 'run', 'opened', 'notes', 'alive', 'view', 'underruns')
        status = dict(zip(names, struct.unpack('>9I', self.console.read(plan.STATUS, 36))))
        return status if (status['magic'], status['id']) == (plan.STATUS_MAGIC, self.id) else None

    def read_new_notes(self):
        status = self.read_status()
        count = min(status['notes'], plan.NOTES_MAX) if status else 0
        if count <= len(self.notes):
            return []
        start = len(self.notes)
        data = self.console.read(plan.NOTES + start * plan.NOTE_SIZE, (count - start) * plan.NOTE_SIZE)
        new = [Note(data[i:i + plan.NOTE_SIZE]) for i in range(0, len(data), plan.NOTE_SIZE)]
        for i, note in enumerate(new):
            if note.number != start + i + 1:
                new = new[:i]       # Not written yet
                break
        self.notes += new
        return new

    def find(self, *kinds):
        return [note for note in self.notes if note.what in kinds]


def write_png(path, pixels, width, height):
    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))
    rows = b''.join(b'\0' + pixels[y * width * 3:(y + 1) * width * 3] for y in range(height))
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 2, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(rows)) + chunk(b'IEND', b''))


def save_picture(path, data, control, width):
    """What the VI showed. False if it was off, or a picture of a few colors, like a black one."""
    is_wide = control & 3 == 3
    if control & 3 < 2 or not 0 < width <= 1024:
        return False
    size = 4 if is_wide else 2
    height = min(len(data) // (width * size), 240 if width <= 400 else 480)
    count = width * height
    if is_wide:
        pixels = b''.join(data[i:i + 3] for i in range(0, count * 4, 4))
    else:
        pixels = bytes(channel for p in struct.unpack_from(f'>{count}H', data) for channel in (p >> 11 << 3, (p >> 6 & 31) << 3, (p >> 1 & 31) << 3))
    write_png(path, pixels, width, height)
    return len(set(pixels[i:i + 3] for i in range(0, len(pixels), 3 * 97))) > 8


def check_state(state):
    """Whether the state is complete by its own checksums."""
    faults = []
    if checksum(state[:HEADER_SUM_OFFSET]) != struct.unpack_from('>II', state, HEADER_SUM_OFFSET):
        faults.append('the checksum of the header is wrong')
    if checksum(state[HEADER_SIZE:]) != struct.unpack_from('>II', state, BODY_SUM_OFFSET):
        faults.append('the checksum of the rest is wrong')
    return faults


def compare_memory(state, sums):
    """Names each piece of the memory of the game that was put back with other contents than it had when it was suspended."""
    memory = bytearray(state[MEMORY_OFFSET:])
    for start, end in CODE:
        memory[start:end] = bytes(end - start)
    pieces = [(start, min(start + SUM_SIZE, SCRATCH)) for start in range(0, SCRATCH, SUM_SIZE)] + [(SCRATCH, PANEL), (PANEL, MEMORY_SIZE)]
    return [f'{start:06X} to {end:06X}' for i, (start, end) in enumerate(pieces) if checksum(memory[start:end]) != struct.unpack_from('>II', sums, i * 8)]


def ends_with_full_sync(state, registers):
    """The same as in load_rdp_position()."""
    in_dmem, end = registers['dpc_status'] & 1, registers['dpc_end']
    memory = state[HEADER_SIZE:MEMORY_OFFSET] if in_dmem else state[MEMORY_OFFSET:]
    return 8 <= end <= (0x1000 if in_dmem else MEMORY_SIZE) and memory[end - 8] == 0xE9


def compare_registers(state, now):
    before, after = get_registers(state), get_registers(now)
    for name in ('vi4', 'sound_left0', 'sound_left1', 'sound_interrupt'):       # The line that the TV draws. The sound starts last of all.
        del before[name]
    # The CPU ignores the bits of an address that are under the mask, and tlbwi writes them as 0. An entry that the game never set still
    # has them from the power on. Only in EntryHi, and the masks themselves have to be the same.
    for i in range(32):
        before[f'tlb{i}.hi'] &= ~before[f'tlb{i}.mask']
    if not ends_with_full_sync(state, before):
        for name in ('dpc_start', 'dpc_end', 'dpc_current'):
            del before[name]    # Not put back either, the game tells the RDP the place of its next list
    elif before['dpc_current'] == before['dpc_end']:
        before['dpc_start'] = before['dpc_end'] - 8     # The RDP gets the last command again, see load_rdp_position()
        if after['dpc_start'] != before['dpc_start']:
            before['dpc_start'] = get_registers(state)['dpc_start']
    speed = before['ai_dacrate']
    if abs(after['ai_dacrate'] - speed) * 100 <= speed:
        del before['ai_dacrate']    # Measured both times
    return [f'{name} {before[name]:X} is {after[name]:X}' for name in before if before[name] != after[name]]

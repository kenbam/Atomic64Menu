"""Cheats as codes: reading and writing files, and what the menu's cheat engine can do with them."""
import re
from dataclasses import dataclass, field

CODE = re.compile(r'([0-9A-F]{8})(?![0-9A-F])\s*([0-9A-F]{4})(?![0-9A-F])\s*(.*)', re.I)
# What stands before the name in a line that is_broken_code()
BROKEN_CODE = re.compile(r'([0-9A-Fx?*]{12}(?!\S)\s*|\S+\s*([0-9A-Fx?*]{1,6}(?!\S)\s*)?)', re.I)
# A letter in UTF-8 that the menu can show, or any other byte
LETTER = re.compile(rb'([\x20-\x7E]|[\xC2-\xDF][\x80-\xBF]|[\xE0-\xEF][\x80-\xBF]{2}|[\xF0-\xF4][\x80-\xBF]{3})|.', re.S)
NOTE_MAX_BYTES = 200
CODE_WORD = re.compile(r'[0-9A-Fx?*]+(?!\S)', re.I)
WRITES = (*range(0x80, 0x88), *range(0xA0, 0xA8))      # Some lists have 84 to 87, the menu takes them as 80 and 81
BOOT_WRITES = (0xF0, 0xF1)
CONDITIONS = (0xD0, 0xD1, 0xD2, 0xD3)
REPEATER = 0x50
ENABLERS = (0xCC, 0xDE, 0xEE, 0xFF)
MAX_CONDITIONS = 8

# From src/boot/cheats.h and special_games in src/boot/cheats.c, by the middle of the game code
ENGINE_SIZE = 0x10000
ENGINE_SIZES = {'NDO': 0x200, 'NPD': 0x2000, 'NZS': 0xF80, 'NDP': 0xF80, 'CZL': 0xF80}
ENGINES = {'NDO': 0x805FAE00, 'NPD': 0x8075C000}    # The others have it at ENGINE
ENGINE = 0x807C5C00
VECTORS_END = 0x80000300
BEHIND_VECTORS = ((0x80000010, 0x80000080), (0x80000090, 0x80000100))      # Room for a small routine
PATCHER = 0x80700000
MEMORY_END = 0x80800000
ENGINE_TAIL = 16


@dataclass
class Cheat:
    name: str
    codes: list = field(default_factory=list)       # (address, value)
    note: str = ''

    def key(self):
        return tuple(self.codes)

    def writes(self):
        """Every address this changes, as (address, value, bytes)."""
        repeat = None
        for address, value in self.codes:
            kind = address >> 24
            if kind == REPEATER:
                repeat = ((address >> 8) & 0xFF, address & 0xFF, value)
            elif kind in WRITES or kind in BOOT_WRITES:
                count, step, increment = repeat or (1, 0, 0)
                for i in range(count):
                    yield 0x80000000 + (address & 0xFFFFFF) + i * step, (value + i * increment) & 0xFFFF, 1 + (kind & 1)
                repeat = None

    def conditions(self):
        return [(0x80000000 | (a & 0xFFFFFF), v, 1 + (a >> 24 & 1)) for a, v in self.codes if a >> 24 in CONDITIONS]


def engine_bytes(cheat):
    """The size of the program that the menu makes from a cheat."""
    size = sum(16 * (2 if a >> 24 & 1 and a & 1 else 1) for a, v in cheat.codes if a >> 24 in CONDITIONS)
    for address, value, width in cheat.writes():
        size += 24 if width == 2 and address & 1 else 12
    return size


def problem(cheat, game_code):
    """Why the cheat can't work with the menu's cheat engine, or None."""
    kinds = [a >> 24 for a, v in cheat.codes]
    if any(k in (0x88, 0x89, 0xA8, 0xA9) for k in kinds):
        return 'needs the button of a GameShark'
    if any(k not in WRITES + BOOT_WRITES + CONDITIONS + (REPEATER,) + ENABLERS for k in kinds):
        return 'code type without support'
    if not any(k in WRITES + BOOT_WRITES for k in kinds) or kinds[-1] in CONDITIONS + (REPEATER,):
        return 'incomplete'
    if any(a == REPEATER and b not in WRITES for a, b in zip(kinds, kinds[1:])):
        return 'repeats something other than a write'
    if any(a in CONDITIONS and b in BOOT_WRITES + ENABLERS for a, b in zip(kinds, kinds[1:])):
        return 'a condition for something other than a write'
    if any(all(k in CONDITIONS for k in kinds[i:i + MAX_CONDITIONS + 1]) for i in range(len(kinds) - MAX_CONDITIONS)):
        return 'too many conditions'
    if any(k == REPEATER and (a >> 8 & 0xFF) == 0 for k, (a, v) in zip(kinds, cheat.codes)):
        return 'repeats nothing'
    odd = [a for a, v in cheat.codes if a >> 24 == 0xD3 and a & 1]
    if odd:
        return 'compares 16 bits at an odd address'
    if engine_bytes(cheat) + ENGINE_TAIL > ENGINE_SIZES.get(game_code[:3], ENGINE_SIZE):
        return 'too large'
    engine = ENGINES.get(game_code[:3], ENGINE)
    writes = [(a, a + w) for a, v, w in cheat.writes()]
    if max(end for _, end in writes) > MEMORY_END or any(a >= MEMORY_END for a, v, w in cheat.conditions()):
        return 'past the end of the memory'
    low = [(start, end) for start, end in writes if start < VECTORS_END]
    if any(not any(first <= start and end <= last for first, last in BEHIND_VECTORS) for start, end in low) \
            or any(a >> 24 in BOOT_WRITES and (a & 0xFFFFFF) < VECTORS_END - 0x80000000 for a, v in cheat.codes):
        return 'in the exception vectors'
    if any(start < engine + ENGINE_SIZES.get(game_code[:3], ENGINE_SIZE) and end > engine for start, end in writes):
        return 'in the cheat engine'
    if any(a >> 24 in BOOT_WRITES and (a & 0xFFFFFF) + 2 > PATCHER - 0x80000000 for a, v in cheat.codes):
        return 'in the part that starts the cheat engine'
    return None


def is_broken_code(line):
    """Whether a line without a usable code was meant as one."""
    word = CODE_WORD.match(line)
    if not word or len(word[0]) < 6 or not re.search('[0-9A-F]', word[0], re.I) or not re.search('[0-9x?*]', word[0], re.I):
        return False
    value = CODE_WORD.match(line[word.end():].strip())
    return len(word[0]) in (8, 12) or bool(value) and len(value[0]) <= 6


def read_list(text):
    """The menu's cheat files (.datel.txt). The same rules as cheat_list_load(), tests/host/test_cheat_lines.py compares them."""
    cheats, current, broken = [], None, []
    for line in text.removeprefix('\ufeff').split('\n'):
        line = line.strip()
        code = line.removeprefix(':').strip()
        match = CODE.fullmatch(code)
        address, value, name = (int(match[1], 16), int(match[2], 16), match[3].strip()) if match else (0, 0, '')
        unusable = not match and is_broken_code(code)
        if unusable:
            name = code[BROKEN_CODE.match(code).end():]
            digits = re.match('[0-9A-F]{8}', code, re.I)
            address = int(digits[0], 16) if digits else 0       # Of a repeater, the next line belongs to it
        elif address == value == 0:
            if not line.startswith(('#', ';', '/')):
                current = None
            continue
        after_repeater = current and current.codes[-1][0] >> 24 == REPEATER
        if current is None or (name and name != current.name and not after_repeater):
            current = Cheat(name or code)
            cheats.append(current)
        current.codes.append((address, value))
        if unusable:
            broken.append(current)
    return [cheat for cheat in cheats if not any(cheat is other for other in broken)]


def read_note(text):
    """The note for the player, or ''. The same rules as read_note() in cheat_list.c, tests/host/test_cheat_lines.py compares them."""
    for line in text.removeprefix('\ufeff').split('\n'):
        code = line.strip().removeprefix(':').strip()
        match = CODE.fullmatch(code)
        if int(match[1] + match[2], 16) if match else is_broken_code(code):
            break
        match = re.fullmatch(r'[ \t]*#[ \t]*note:[ \t]*(.*)', line, re.I | re.S)
        if match:
            letters = b''.join(letter or b' ' for letter in LETTER.findall(match[1].encode('utf-8', 'surrogateescape'))).lstrip(b' ')
            note = b''
            for letter in LETTER.findall(letters):
                if len(note + letter) > NOTE_MAX_BYTES:
                    break
                note += letter
            note = note[:1] + note[1:].rstrip(b' *')
            if note:
                return note.decode('utf-8', 'surrogateescape')
    return ''


def write_list(cheats, note=''):
    out = [f'# note: {note}', ''] if note else []
    for cheat in cheats:
        for i, (address, value) in enumerate(cheat.codes):
            out.append(f': {address:08X} {value:04X}' + (f' {cheat.name}' if i == 0 else ''))
        out.append('')
    return '\n'.join(out)

"""Cheats as codes: reading and writing files, and what the menu's cheat engine can do with them."""
import re
from dataclasses import dataclass, field

CODE = re.compile(r'([0-9A-F]{8})\s+([0-9A-F]{4})(?![0-9A-F])\s*(.*)', re.I)
WRITES = (0x80, 0x81, 0xA0, 0xA1)
BOOT_WRITES = (0xF0, 0xF1)
CONDITIONS = (0xD0, 0xD1, 0xD2, 0xD3)
REPEATER = 0x50
ENABLERS = (0xCC, 0xDE, 0xEE, 0xFF)
MAX_CONDITIONS = 8

# From src/boot/cheats.h and special_games in src/boot/cheats.c, by the middle of the game code
ENGINE_SIZE = 0x10000
ENGINE_SIZES = {'NDO': 0x200, 'NPD': 0x2000, 'NZS': 0xF80, 'NDP': 0xF80, 'CZL': 0xF80}
SEES_ALL_MEMORY = ('NDO', 'NPD', 'NZS', 'NDP')      # The others see 4 MB while cheats are on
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
                    yield 0x80000000 | (address & 0x7FFFFF) + i * step, (value + i * increment) & 0xFFFF, 1 + (kind & 1)
                repeat = None

    def conditions(self):
        return [(0x80000000 | (a & 0x7FFFFF), v, 1 + (a >> 24 & 1)) for a, v in self.codes if a >> 24 in CONDITIONS]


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
    if any(k == REPEATER and (a >> 8 & 0xFF) == 0 for k, (a, v) in zip(kinds, cheat.codes)):
        return 'repeats nothing'
    odd = [a for a, v in cheat.codes if a >> 24 == 0xD3 and a & 1]
    if odd:
        return 'compares 16 bits at an odd address'
    if engine_bytes(cheat) + ENGINE_TAIL > ENGINE_SIZES.get(game_code[:3], ENGINE_SIZE):
        return 'too large'
    addresses = [a for a, v, w in cheat.writes()]
    if max(addresses) >= 0x80400000 and game_code[:3] not in SEES_ALL_MEMORY:
        return 'in memory the game does not see'
    if min(addresses) < 0x80000300:
        return 'in the exception vectors'
    return None


def read_list(text):
    """The menu's cheat files (.datel.txt). The same rules as cheat_list_load()."""
    cheats, current = [], None
    for line in text.splitlines():
        line = line.strip()
        match = CODE.fullmatch(line.lstrip(':').strip())
        if not match:
            if not line.startswith(('#', ';', '/')):
                current = None
            continue
        address, value, name = int(match[1], 16), int(match[2], 16), match[3].strip()
        if current is None or (name and name != current.name):
            current = Cheat(name or f'{match[1]} {match[2]}')
            cheats.append(current)
        current.codes.append((address, value))
    return cheats


def write_list(cheats):
    out = []
    for cheat in cheats:
        for i, (address, value) in enumerate(cheat.codes):
            out.append(f': {address:08X} {value:04X}' + (f' {cheat.name}' if i == 0 else ''))
        out.append('')
    return '\n'.join(out)

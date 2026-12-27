"""Reads the cheat files of Project64 (Config/Cheats/*.cht). They are for one exact ROM, named by its check codes."""
import glob
import os
import re

from cheat_codes import Cheat
from cheat_names import option_name, plain_name, without_part

# Longer choices, such as every item for every slot, only fill the list
OPTIONS_MAX = 64
GROUP_MAX = 60
NUMBERED = re.compile(r'(slot|letter|position|option) ?#?\d+|\d+(st|nd|rd|th) position', re.I)
SECTION = re.compile(r'\[([0-9A-F]{8})-([0-9A-F]{8})-C:[0-9A-F]{2}\]', re.I)
LINE = re.compile(r'([0-9A-F]{8}) ([0-9A-F?]{4})(?::[0-9A-F]{4})?', re.I)
VERSION = re.compile(r'\s*\((?:V|Rev )[\d.]+\w?\)', re.I)
OPTION = re.compile(r'([0-9A-F]{2,4}) (.+)', re.I)
# "Only put this on in the lobby or it will crash the game": the menu turns cheats on before the game starts
CRASHES = re.compile(r'\b(will|can|could|may|might|cause|or|and)\b.*(\bcrash|\bfreez|\bhang)', re.I)
HELPS = re.compile(r'\bfix(es)?\b|if emulator hangs', re.I)
CORRECTIONS = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'corrections.txt')
ANY = -1                # In place of an address: the game stops with any cheat
NOTE_LETTERS = 51       # What fits on a line in the Classic look


class Entry:
    def __init__(self, path):
        self.path, self.codes, self.options, self.note = path, [], [], ''
        self.again = False      # A correction that is also in the database

    def cheats(self):
        """One cheat, or one for each choice. None if a choice doesn't fit the codes."""
        if not any('?' in value for _, value in self.codes):
            return [Cheat(self.path, [(a, int(v, 16)) for a, v in self.codes], self.note)]
        options = [(digits, text.strip()) for digits, text in self.options if re.search(r'\w', text) and not re.search(r'hang|crash|freezes|glitch(ed|es)|\?$', text, re.I)]
        # "Off" writes something too, but nobody turns a cheat on for that
        on = [(digits, text) for digits, text in options if not re.fullmatch(r'(always )?(off|disabled?|normal|no|none|default)', text, re.I)]
        if not on:
            return None
        out = []
        for digits, text in on:
            codes = []
            for address, value in self.codes:
                if '?' in value:
                    marks = value.count('?')
                    value = value.replace('?' * marks, digits.zfill(marks)[-marks:])
                    if '?' in value:
                        return None
                codes.append((address, int(value, 16)))
            single = len(on) == 1 and re.fullmatch(r'(always )?(on|enabled?|yes)', text, re.I)
            out.append(Cheat(self.path + ('' if single else '\0' + text), codes, self.note))
        return out


def too_many(entries):
    """The entries that are only one of many similar choices."""
    groups = {}
    for entry in entries:
        if any('?' in value for _, value in entry.codes):
            groups.setdefault(re.sub(r'\d+', '#', entry.path), []).append(entry)
    out = set()
    for group in groups.values():
        if NUMBERED.search(group[0].path) and len(group) > 2 or len(group[0].options) > OPTIONS_MAX:
            out.update(map(id, group))
        else:
            while len(group) > 1 and sum(len(entry.options) for entry in group) > GROUP_MAX:
                out.add(id(group.pop()))
    return out


def join_parts(entries):
    """Some cheats are split into parts that only work together."""
    out, first = [], {}
    for entry in entries:
        entry.path, is_part = without_part(entry.path)
        if is_part and entry.path in first:
            first[entry.path].codes += entry.codes
        else:
            out.append(entry)
            if is_part:
                first[entry.path] = entry
    return out


def read(folder, left_out=None, corrections=CORRECTIONS):
    """{check code: (file name, [Entry])}. LEFT_OUT gets the entries that corrections.txt takes out, {check code: [Entry]}."""
    games = {}
    for path in sorted(glob.glob(os.path.join(glob.escape(folder), '*.cht'))):
        entries, entry = None, None
        with open(path, encoding='latin1') as f:
            for line in f.read().splitlines():
                line = line.strip()
                section = SECTION.fullmatch(line)
                if section:
                    entries, entry = [], None
                    games.setdefault((section[1] + section[2]).upper(), (os.path.basename(path)[:-4], entries))
                elif line.startswith('$') and entries is not None:
                    entry = Entry(line[1:])
                    entries.append(entry)
                elif line.startswith('Note=') and entry:
                    entry.note = line[5:]
                elif entry and LINE.fullmatch(line):
                    match = LINE.fullmatch(line)
                    entry.codes.append((int(match[1], 16), match[2].upper()))
                elif entry and OPTION.fullmatch(line):
                    match = OPTION.fullmatch(line)
                    entry.options.append((match[1], match[2]))
    for _, entries in games.values():
        entries[:] = [entry for entry in entries if not CRASHES.search(entry.note) or HELPS.search(entry.note)]
    return corrected(games, corrections, left_out)


def read_corrections(path=CORRECTIONS):
    """{check code: (first addresses of wrong cheats, [Entry])}, measured in the running games"""
    out, entries = {}, None
    with open(path, encoding='utf-8') as f:
        for line in f.read().splitlines():
            line = line.partition('#')[0].strip()
            if line.startswith('['):
                wrong, entries = out.setdefault(line[1:17], (set(), []))
            elif line.startswith('note '):
                pass        # read_notes()
            elif line.startswith('without '):
                wrong.add(ANY if line[8:] == 'any cheat' else int(line[8:], 16))
            elif line:
                again = line.startswith('again ')
                address, value, *name = line.removeprefix('again ').split(' ', 2)
                if name:
                    entries.append(Entry(name[0]))
                    entries[-1].again = again
                entries[-1].codes.append((int(address, 16), value))
    return out


def read_notes(path=CORRECTIONS):
    """{check code: what the menu shows below the cheats}. A note that the screen would cut is an error."""
    notes, check_code = {}, ''
    with open(path, encoding='utf-8') as f:
        for line in f.read().splitlines():
            if line.startswith('['):
                check_code = line[1:17]
            elif line.startswith('note '):
                notes[check_code] = line[5:].strip()
                if not notes[check_code].isascii() or len(notes[check_code]) > NOTE_LETTERS:
                    raise ValueError(f'{path}: the note of {check_code} has to be {NOTE_LETTERS} plain letters or less')
    return notes


def corrected(games, path=CORRECTIONS, left_out=None):
    corrections = read_corrections(path)
    without_unmoved(games, corrections)
    for check_code, (wrong, right) in corrections.items():
        if check_code in games:
            entries = games[check_code][1]
            out = [entry for entry in entries if entry.codes and (entry.codes[0][0] in wrong or ANY in wrong)]
            if left_out is not None:
                left_out[check_code] = out
            entries[:] = right + [entry for entry in entries if entry not in out]
    return games


def without_unmoved(games, checked=()):
    """Some files have codes of another version of the game. When a cheat has the same addresses in two versions and others moved,
    one of the two is wrong, and nothing here says which. When no address moved, the whole file can be a copy, so only the versions
    that were checked in the running game keep it."""
    versions = {}
    for check_code, (name, entries) in games.items():
        places = {entry.path: tuple(address for address, _ in entry.codes) for entry in entries}
        versions.setdefault(VERSION.sub('', name), []).append((check_code, entries, places))
    for group in versions.values():
        wrong = set()
        copied = set()
        for i, (first, _, one) in enumerate(group):
            for second, _, other in group[i + 1:]:
                same = {path for path in one.keys() & other.keys() if one[path] == other[path]}
                if same != one.keys() & other.keys():
                    wrong |= {(path, one[path]) for path in same}
                elif same:
                    copied |= {first, second}
        for check_code, entries, _ in group:
            if check_code in copied and check_code not in checked:
                entries.clear()
            entries[:] = [entry for entry in entries if (entry.path, tuple(address for address, _ in entry.codes)) not in wrong]
    return games


def convert(entries):
    """The cheats with plain names, and the names of those that were left out because of their many choices."""
    cheats, skipped = [], []
    entries = join_parts(entries)
    many = too_many(entries)
    for entry in entries:
        made = [] if not entry.codes else None if id(entry) in many else entry.cheats()
        if made is None:
            skipped.append(plain_name(entry.path))
            continue
        for cheat in made:
            path, _, option = cheat.name.partition('\0')
            cheat.name = plain_name(path) + (': ' + option_name(option) if option else '')
            cheats.append(cheat)
    return cheats, skipped

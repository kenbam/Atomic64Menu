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


class Entry:
    def __init__(self, path):
        self.path, self.codes, self.options, self.note = path, [], [], ''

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


def read(folder):
    """{check code: (file name, [Entry])}"""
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
    return without_unmoved(games)


def without_unmoved(games):
    """Some files have codes of another version of the game. When a cheat has the same addresses in two versions and others moved,
    one of the two is wrong, and nothing here says which."""
    versions = {}
    for name, entries in games.values():
        places = {entry.path: tuple(address for address, _ in entry.codes) for entry in entries}
        versions.setdefault(VERSION.sub('', name), []).append((entries, places))
    for group in versions.values():
        wrong = set()
        for i, (_, one) in enumerate(group):
            for _, other in group[i + 1:]:
                same = {path for path in one.keys() & other.keys() if one[path] == other[path]}
                if same != one.keys() & other.keys():
                    wrong |= {(path, one[path]) for path in same}
        for entries, _ in group:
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

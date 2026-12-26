"""Takes cheats out of the merged lists of cheat sites, where every version of a game is in one file."""
import re

from cheat_codes import Cheat
from cheat_names import tidy

ENOUGH = 24             # A game with this many cheats from the database needs no others
SURE = 0.3              # A name that is there once can still be for any version if other names are there twice
SAME_VERSION = 0.1      # Share of the addresses of the database that a list for the same version also has. By chance it is 0
# Without a value to choose they do nothing useful, or they are not cheats at all
USELESS = re.compile(r'modif|activator|enable code|must be on|master code|button|digit|\(m\)|enabler|^[0-9A-F]{8}\b|\b[0-9A-F]{8} [0-9A-F]{4}\b|\?\?|patched|crash|freezes|glitch|percentage|see above|description$|^(player|worm|name)\b[^,]*\d$|^\d+\w\w\.? (frame|character|quarter)', re.I)


def places(cheats):
    return {address for cheat in cheats for address, _, _ in cheat.writes()}


def split_versions(cheats):
    """[names that are there once, first code of the others, second code, ...]: the lists have the versions in order."""
    names = {}
    for cheat in cheats:
        same = names.setdefault(cheat.name.lower(), [])
        if cheat.key() not in [other.key() for other in same]:
            same.append(cheat)
    out = [[]]
    for same in names.values():
        if len(same) == 1:
            out[0].append(same[0])
            continue
        for i, cheat in enumerate(same, 1):
            if i == len(out):
                out.append([])
            out[i].append(cheat)
    return out


def usable(cheats):
    out = []
    for cheat in cheats:
        name = re.sub(r'\W*\bP1 (?:and )?P2$', ', Players 1 and 2', tidy(cheat.name))
        name = re.sub(r'^\d+ (?=Max )', '', name)
        name = re.sub(r'\W*\bP(?:layer )?([1-4])$', r', Player \1', name)
        name = re.sub(r'^P([1-4]) (Infinite|No|Max) (.+)', r'\2 \3, Player \1', name)
        if re.search('[A-Za-z]', name) and not name.startswith(',') and not USELESS.search(cheat.name):
            out.append(Cheat(name[0].upper() + name[1:], list(cheat.codes)))
    return out


def same_version(known, old):
    """The cheats of an old list that must be for the same version as the known ones, because many addresses are the same."""
    addresses = places(known)
    if len(known) >= ENOUGH or not addresses:
        return []
    out = []
    groups = split_versions(old)
    for i, group in enumerate(groups):
        shared = len(places(group) & addresses)
        if shared >= min(3, len(addresses)) and shared >= (SURE if i == 0 and len(groups) > 1 else SAME_VERSION) * len(addresses):
            out += group
    return new_ones(known, usable(out))


def new_ones(known, cheats):
    """Without what the database already has, maybe under another name or at another address."""
    addresses = places(known)
    words = {frozenset(re.findall(r'\w+', cheat.name.lower())) for cheat in known}
    return [cheat for cheat in cheats if not places([cheat]) <= addresses and frozenset(re.findall(r'\w+', cheat.name.lower())) not in words]

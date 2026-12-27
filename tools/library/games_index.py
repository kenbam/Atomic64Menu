#!/usr/bin/env python3
"""games_index.py [-o FILE]

Makes games.idx: what is known about all games in tools/setup/games.json, for the lists and Discover. Copied to the card as
menu/games.idx, the menu makes its list of the games on the card with it, see library_maker.c. make_library_index.py does the
same on a PC. Only what ships with the menu goes into it. The playlists in it say which games are worth suggesting.
"""
import argparse
import collections
import math
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.join(HERE, '..', 'setup'), HERE]
import games as game_data       # noqa: E402
import text_pack                # noqa: E402
from game_texts import read_ini         # noqa: E402
from save_file import save_file         # noqa: E402

# Same as in library_maker.c
MAGIC = 0x47414D31      # "GAM1"
HEADER = struct.Struct('>IHHII')
ENTRY = struct.Struct('>QIIIIIIIHHBBBBBBH')
SIMILAR = 32            # Most of them are not on a card, the first 8 that are go into its list
NONE = 0xFFFF
DEVELOPER_UNKNOWN = 1

PLAYLISTS = (os.path.join(HERE, '..', 'playlists'), os.path.join(HERE, '..', '..', 'playlists', 'examples'))
VAGUE = {'Driving', 'General', 'Miscellaneous', 'Traditional', 'Individual', 'Team', 'Alternative', '2D', '3D', 'Sim', 'Other'}
# Stadium 2 in Japan is the first one elsewhere, and there is a second, Japanese Bomberman 64. Their titles are those of other games.
OTHER_TITLE = ('CP2', 'NHA')
SERIES_SCORE, LIST_SCORE, PLAYERS_SCORE, DEVELOPER_SCORE, SIMILAR_MINIMUM = 12, 0.4, 1, 1, 3


def split_genres(genre):
    return list(dict.fromkeys(g.strip() for g in genre.split(',') if g.strip()))


def shown_genres(genre):
    """A few words for the screen, broad to narrow."""
    genres = split_genres(genre)
    return ', '.join(([g for g in genres if g not in VAGUE] or genres)[:3])


def plain_title(title):
    """Titles that only differ in capitals, spaces or signs belong to the same game."""
    return re.sub(r'[\0-/:-@\[-`{-\x7f]', '', title).translate({c: c + 32 for c in range(65, 91)})


def playlist_codes(text):
    """The first three letters of the games that a playlist names by code."""
    found = re.findall(r'^\s*#SC64_GAME=((?:\w{4},)*\w{4})(?!\S)', text, re.I | re.M)
    return {code[:3].upper() for codes in found for code in codes.split(',')}


class Entry:
    def __init__(self, code, game):
        self.code, self.key = code, game_data.key_of(code)
        meta = {}
        read_ini(game_data.texts(game)[text_pack.INI], meta)
        self.title, self.hook, self.genre = meta['name'], meta.get('hook', ''), meta.get('genre', '')
        self.publisher, self.series = meta.get('publisher', ''), meta.get('series', '')
        self.has_developer = 'developer' in meta
        self.developer = meta.get('developer', self.publisher)
        self.players = (min(meta.get('least', 1), 255), min(meta['most'], 255)) if meta.get('most') else (0, 0)
        self.year, self.month_day = meta.get('year', 0), meta.get('date', (0, 0))
        self.lists = set()

    def is_hack(self):
        """Known by the check code of one ROM."""
        return len(self.code) == 16


def group_entries(entries):
    """All versions of a game. Their titles and codes can differ, but not both."""
    groups = {}
    for entry in entries:
        names = {entry.key}
        if not entry.is_hack():
            names.add('code ' + entry.code[:3])
            if entry.hook:
                names.add('hook ' + entry.hook)
            if entry.code[:3] not in OTHER_TITLE:
                names.add('title ' + plain_title(entry.title))
        same = {id(groups[name]): groups[name] for name in names if name in groups}
        merged = ([entry], set(names))
        for others, other_names in same.values():
            merged[0].extend(others)
            merged[1].update(other_names)
        groups.update((name, merged) for name in merged[1])
    found = {id(group): group[0] for group in groups.values()}.values()
    # The American version stands for the others.
    return sorted((sorted(group, key=lambda e: ('EPUAJ'.find(e.code[3]) % 9, e.key)) for group in found), key=lambda group: group[0].key)


def find_similar(groups):
    """For each group the numbers of the others that are most like it."""
    best = [group[0] for group in groups]
    words = [{'g ' + g for g in split_genres(e.genre)} | {f'l {name}' for name in e.lists} for e in best]
    count = collections.Counter(word for own in words for word in own)
    weight = {word: math.log(len(best) / n) * (LIST_SCORE if word[0] == 'l' else 1) for word, n in count.items()}
    result = []
    for i, game in enumerate(best):
        scores = []
        for k, other in enumerate(best):
            if i == k:
                continue
            score = sum(weight[word] for word in sorted(words[i] & words[k]))
            score += SERIES_SCORE * (game.series != '' and game.series == other.series)
            if score > 0:
                score += DEVELOPER_SCORE * (game.developer != '' and game.developer == other.developer)
                score += PLAYERS_SCORE * (game.players[1] == other.players[1])
                # Of two that are as close, the better known one.
                score += min(len(other.lists), 4) / 4
            if score >= SIMILAR_MINIMUM:
                scores.append((-score, k))
        result.append([k for _, k in sorted(scores)[:SIMILAR]])
    return result


class GamesIndex:
    """All known games, their versions together, and which are like which."""

    def __init__(self, games=None, playlists=PLAYLISTS):
        games = games or game_data.Games()
        self.entries = sorted((Entry(code, game) for code, game in games.by_code.items()), key=lambda entry: entry.key)
        self.by_key = {entry.key: entry for entry in self.entries}
        self.groups = group_entries(self.entries)
        lists = []
        for folder in playlists:
            for name in sorted(os.listdir(folder)) if os.path.isdir(folder) else ():
                with open(os.path.join(folder, name), encoding='utf-8-sig') as f:
                    lists.append(playlist_codes(f.read()))
        for number, group in enumerate(self.groups):
            named = {i for i, codes in enumerate(lists) if any(e.code[:3] in codes and not e.is_hack() for e in group)}
            for entry in group:
                entry.group, entry.lists = number, named
        self.similar = find_similar(self.groups)
        self.data = self.write()
        self.stamp = HEADER.unpack_from(self.data)[4]

    def find_code(self, code):
        """The entry of a game code, or of the same game in another region. Homebrew all has the same code."""
        if len(code) != 4 or not code.isascii() or not code.isalnum() or code[1:3] == 'ED':
            return None
        keys = [text_pack.code_key(code)] + [text_pack.code_key(code[:3] + region) for region in text_pack.REGIONS]
        return next((self.by_key[key] for key in keys if key in self.by_key), None)

    def find_rom(self, check_code):
        return self.by_key.get(int(check_code, 16)) if int(check_code, 16) >> 32 else None

    def write(self):
        strings, offsets = bytearray(b'\0'), {'': 0}

        def text(value):
            if value not in offsets:
                offsets[value] = len(strings)
                strings.extend(value.encode() + b'\0')
            return offsets[value]

        body = bytearray()
        for e in self.entries:
            body += ENTRY.pack(e.key, *map(text, (e.title, e.hook, shown_genres(e.genre), e.developer, e.genre, e.publisher, e.series)), e.year, e.group,
                               *e.month_day, *e.players, min(255, 4 + 12 * len(e.lists)), 0 if e.has_developer else DEVELOPER_UNKNOWN, 0)
        for similar in self.similar:
            body += struct.pack(f'>{SIMILAR}H', *similar, *[NONE] * (SIMILAR - len(similar)))
        strings.extend(bytes(-len(strings) % 4 or 4))
        body += strings
        checksum = text_pack.checksum_of(text_pack.FNV_BASIS, (word for word, in struct.iter_unpack('>I', body)))
        return HEADER.pack(MAGIC, len(self.entries), len(self.groups), len(strings), checksum) + body


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('-o', '--output', default='games.idx')
    arguments = parser.parse_args()
    index = GamesIndex()
    save_file(arguments.output, index.data)
    print(f'{arguments.output}: {len(index.entries)} versions of {len(index.groups)} games, {len(index.data)} bytes')


if __name__ == '__main__':
    main()

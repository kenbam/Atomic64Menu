#!/usr/bin/env python3
"""make_library_index.py CARD [OVERLAY...]

Writes CARD/menu/library.idx, which the Discover tab and "More like this" read.
Run it again after adding games, or changing metadata or playlists. Files in an OVERLAY folder win over those on the card.
Playlists in the folders Playlists, Custom, Fun, History and Ranked say which games are worth suggesting.
With -o FILE the index goes to FILE, and the card is only read.
"""
import argparse
import collections
import math
import os
import re
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'covers'))
from make_cover_pack import Card, has_readable_name, key, name_on_card, read_header, walk_games     # noqa: E402
from game_texts import GameTexts      # noqa: E402
from save_file import save_file       # noqa: E402

# Same as in library_index.c
MAGIC = 0x4C494231      # "LIB1"
SIMILAR = 8
RECORD = struct.Struct('>QQIIIIIHH4sBBBB' + 'H' * SIMILAR)
FACTS = struct.Struct('>IIIBBH')
HEADER = struct.Struct('>IHHII')
MAX_GAMES, MAX_TEXTS = 8192, 1 << 20
NONE = 0xFFFF
DEVELOPER_UNKNOWN = 1

MENU_FILES = ('sc64menu.n64', 'n64flashcartmenu.n64')
DISKS = ('.ndd', '.d64')
DISK_CODE_OFFSET = 0x43670
CURATED = ('playlists', 'custom', 'fun', 'history', 'ranked')    # Other playlists list everything of a kind
HACKS = ('aftermarket', 'hacks', 'homebrew')        # These share the game code of another game
VAGUE = {'Driving', 'General', 'Miscellaneous', 'Traditional', 'Individual', 'Team', 'Alternative', '2D', '3D', 'Sim', 'Other'}
SERIES_SCORE, LIST_SCORE, PLAYERS_SCORE, DEVELOPER_SCORE, SIMILAR_MINIMUM = 12, 0.4, 1, 1, 3


class Game:
    def __init__(self, card, root, relative):
        self.path = name_on_card(relative)
        folder, name = os.path.split(self.path)
        self.stem = os.path.splitext(name)[0]
        self.disk = name.lower().endswith(DISKS)
        self.hack = any(word in folder.lower() for word in HACKS)
        self.code, self.check_code = '\0' * 4, '0' * 16
        full = os.path.join(root, relative)
        if self.disk:
            with open(full, 'rb') as f:
                f.seek(DISK_CODE_OFFSET)
                code = f.read(4).decode('latin1')
            if len(code) == 4 and code.isascii() and code.isalnum():
                self.code = code
        else:
            self.code, _, self.check_code = read_header(full)

        meta = card.texts.facts(self.code, self.check_code)
        self.known = bool(meta)
        self.series = meta.get('series', '')
        self.genre = meta.get('genre', '')
        self.genres = list(dict.fromkeys(g.strip() for g in self.genre.split(',') if g.strip()))
        self.players = (min(meta.get('least', 1), 255), min(meta['most'], 255)) if meta.get('most') else (0, 0)
        if self.hack:
            meta = card.texts.facts_of_rom(self.code, self.check_code)
        plain = re.sub(r'\s+', ' ', re.sub(r'\([^)]*\)|\[[^]]*\]', '', self.stem).replace('_', ' ')).strip() or self.stem
        self.title = meta.get('name') or plain
        self.hook = meta.get('hook', '')
        self.publisher = meta.get('publisher', '')
        self.has_developer = 'developer' in meta
        self.developer = meta.get('developer', self.publisher)
        self.year = meta.get('year', 0)
        self.month_day = meta.get('date', (0, 0))
        self.lists = set()

    def homebrew(self):
        return self.code[1:3] == 'ED'

    def identities(self):
        """Regions and revisions of one game share at least one of these. Their names and codes can differ."""
        if self.hack or self.homebrew():
            return {self.path}
        found = {re.sub(r'\W+', '', self.title.lower())}
        if self.known:
            found.add('code ' + self.code[:3])
        if self.hook:
            found.add('hook ' + self.hook)
        return found

    def preference(self):
        """The best version of a game sorts first."""
        tags = self.stem[len(re.split(r'[(\[]', self.stem)[0]):]
        letter = self.code[3]
        region = 0 if 'USA' in tags or letter == 'E' else 1 if 'T-En' in tags else 2 if 'Europe' in tags or letter == 'P' else 3
        revision = re.search(r'\(Rev (\w+)\)', tags)
        return self.disk, region, '(Beta)' in tags or '(Demo)' in tags, [-ord(c) for c in revision.group(1)] if revision else [0], self.path

    def readable(self):
        return self.preference()[1] < 3 or self.hack

    def shown_genres(self):
        """A few words for the screen, broad to narrow."""
        shown = [g for g in self.genres if g not in VAGUE] or self.genres
        return ', '.join(shown[:3])

    def words(self):
        """What makes games similar, with a prefix per kind."""
        return {'g ' + g for g in self.genres} | {'l ' + name for name in self.lists}


def find_games(card, root):
    card.texts = GameTexts(card.find)
    games = []
    for relative in walk_games(root):
        if os.path.basename(relative).lower() in MENU_FILES:
            continue
        try:
            if not has_readable_name(relative):
                raise OSError('its name has characters that are not UTF-8')
            games.append(Game(card, root, relative))
        except OSError as error:
            print(f'Left out {relative}: {error.strerror or error}', file=sys.stderr)
    return games


def find_versions(games):
    """Returns lists of games that are versions of each other."""
    groups = {}
    for game in games:
        same = {id(groups[i]): groups[i] for i in game.identities() if i in groups}
        merged = [game] + [other for group in same.values() for other in group]
        for other in merged:
            groups.update((i, merged) for i in other.identities())
    return list({id(group): group for group in groups.values()}.values())


def read_playlists(card):
    """Returns the keys of the paths and the game codes in each playlist of the curated folders."""
    names = {}
    for root in card.roots:
        for folder in sorted(os.listdir(root)):
            if folder.lower() in CURATED and os.path.isdir(os.path.join(root, folder)):
                for name in sorted(os.listdir(os.path.join(root, folder))):
                    # "00 All ..." repeats the other lists of its folder.
                    if name.lower().endswith(('.m3u', '.m3u8')) and not name.startswith(('00 ', '.')):
                        names.setdefault(f'{folder}/{name}'.lower(), os.path.join(root, folder, name))
    lists = {}
    for name, path in names.items():
        try:
            with open(path, encoding='utf-8-sig', errors='replace') as f:
                lines = [line.strip().replace('\\', '/') for line in f]
        except OSError as error:
            print(f'Left out {path}: {error.strerror}', file=sys.stderr)
            continue
        if '# Made by make_manuals.py' in lines:
            continue        # It has every game with a manual
        keys = {key(re.sub(r'^\w+:', '', line).lstrip('/')) for line in lines if line and line[0] != '#'}
        codes = [re.match(r'#SC64_GAME=((?:\w{4},)*\w{4})(?!\S)', line, re.I) for line in lines]
        lists[name] = keys, {code[:3].upper() for match in codes if match for code in match[1].split(',')}
    return lists


def find_similar(games, best):
    """For each game the best versions of the games most like it."""
    count = collections.Counter(word for g in best for word in g.words())
    weight = {word: math.log(len(best) / n) * (LIST_SCORE if word[0] == 'l' else 1) for word, n in count.items()}
    result = {}
    for group in best:
        scores = []
        for other in best:
            if other is group or not other.suggest:
                continue
            score = sum(weight[word] for word in group.words() & other.words())
            score += SERIES_SCORE * (group.series != '' and group.series == other.series)
            if score > 0:
                score += DEVELOPER_SCORE * (group.developer != '' and group.developer == other.developer)
                score += PLAYERS_SCORE * (group.players[1] == other.players[1])
                # Of two that are as close, the better known one.
                score += min(len(other.lists), 4) / 4
            if score >= SIMILAR_MINIMUM:
                scores.append((-score, other.path, other))
        result[id(group)] = [other for _, _, other in sorted(scores, key=lambda s: s[:2])[:SIMILAR]]
    return [result[id(g.best)] for g in games]


def write_index(games, similar):
    strings, offsets = bytearray(b'\0'), {'': 0}

    def text(value):
        value = ''.join(c for c in value if c >= ' ')
        if value not in offsets:
            offsets[value] = len(strings)
            strings.extend(value.encode() + b'\0')
        return offsets[value]

    position = {id(g): i for i, g in enumerate(games)}
    records, facts = bytearray(), bytearray()
    for game, others in zip(games, similar):
        indexes = [position[id(o)] for o in others]
        records += RECORD.pack(
            key(game.path), int(game.check_code, 16),
            text(game.path), text(game.title), text(game.hook), text(game.shown_genres()), text(game.developer),
            game.year, position[id(game.best)], game.code.encode('latin1'), *game.players, game.suggest, game.disk,
            *indexes, *[NONE] * (SIMILAR - len(indexes)))
        facts += FACTS.pack(text(game.genre), text(game.publisher), text(game.series), *game.month_day, 0 if game.has_developer else DEVELOPER_UNKNOWN)
    strings.extend(bytes(-len(strings) % 4 or 4))
    if len(games) > MAX_GAMES or len(strings) > MAX_TEXTS:
        raise ValueError(f'There are {len(games)} games, and the menu can list {MAX_GAMES} with {MAX_TEXTS} bytes of names. It would show none.')
    body = bytes(records + facts + strings)
    checksum = 0x811C9DC5
    for word, in struct.iter_unpack('>I', body):
        checksum = (checksum ^ word) * 0x01000193 & 0xFFFFFFFF
    return HEADER.pack(MAGIC, FACTS.size, len(games), len(strings), checksum) + body


def build(card_root, overlays):
    card = Card(overlays + [card_root])
    games = sorted(find_games(card, card_root), key=lambda g: key(g.path))
    versions_of = {id(game): versions for versions in find_versions(games) for game in versions}

    by_key = {key(game.path): game for game in games}
    for name, (paths, codes) in read_playlists(card).items():
        paths = paths | {key(game.path) for game in games if game.code[:3] in codes and not game.hack and not game.disk}
        for path in paths & by_key.keys():
            for version in versions_of[id(by_key[path])]:
                version.lists.add(name)

    for versions in versions_of.values():
        best = min(versions, key=Game.preference)
        for game in versions:
            game.best = best
            # How likely a game is suggested. 0 is never: unknown files, and games in Japanese that fewer than two lists name.
            wanted = game.lists or game.known if best.readable() else len(game.lists) > 1
            game.suggest = min(255, 4 + 12 * len(game.lists)) if wanted else 0
    best = [game for game in games if game.best is game]
    return games, find_similar(games, best)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('card')
    parser.add_argument('overlay', nargs='*')
    parser.add_argument('-o', '--output')
    parser.add_argument('-v', '--verbose', action='store_true', help='print every game')
    arguments = parser.parse_args()
    sys.stdout.reconfigure(errors='replace')

    games, similar = build(arguments.card, arguments.overlay)
    if arguments.verbose:
        for game, others in sorted(zip(games, similar), key=lambda pair: pair[0].path):
            print(f'{game.path}: {game.title} | {game.year} | {game.shown_genres()} | {game.players} | {game.developer} | {game.suggest}'
                  + ('' if game.best is game else f' | see {game.best.path}') + f' | {", ".join(o.title for o in others)}')

    output = arguments.output or os.path.join(arguments.card, 'menu', 'library.idx')
    try:
        data = write_index(games, similar)
        os.makedirs(os.path.dirname(os.path.abspath(output)), exist_ok=True)
        save_file(output, data)
    except (ValueError, OSError) as error:
        sys.exit(f'{output}: {error}')
    print(f'{output}: {len(games)} games, {sum(g.best is g for g in games)} without other versions, {len(data)} bytes')
    for game in games:
        if not game.known:
            print('no metadata:', game.path)


if __name__ == '__main__':
    main()

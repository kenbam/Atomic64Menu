#!/usr/bin/env python3
"""make_library_index.py CARD [OVERLAY...]

Writes CARD/menu/library.idx, which the Discover tab and "More like this" read. The menu adds new games to it by itself, see
library_maker.c, and makes the same list if there is none. Only this tool reads your playlists and menu/metadata for it, so run
it again after changing those. Files in an OVERLAY folder win over those on the card.
Playlists in the folders Playlists, Custom, Fun, History and Ranked say which games are worth suggesting.
With -o FILE the index goes to FILE, and the card is only read.
"""
import argparse
import os
import re
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'covers'))
from make_cover_pack import Card, has_readable_name, key, name_on_card, read_header, walk_games     # noqa: E402
from game_texts import GameTexts      # noqa: E402
from games_index import GamesIndex, plain_title, shown_genres     # noqa: E402
from save_file import save_file       # noqa: E402

# Same as in library_index.c
MAGIC = 0x4C494231      # "LIB1"
SIMILAR = 8
RECORD = struct.Struct('>QQIIIIIHH4sBBBB' + 'H' * SIMILAR)
FACTS = struct.Struct('>IIIBBHIII')
HEADER = struct.Struct('>IHHII')
MAX_GAMES, MAX_TEXTS = 8192, 1 << 20
NONE = 0xFFFF
DEVELOPER_UNKNOWN, KEEP_SUGGEST = 1, 2

MENU_FILES = ('sc64menu.n64', 'n64flashcartmenu.n64')
DISKS = ('.ndd', '.d64')
DISK_CODE_OFFSET = 0x43670
CURATED = ('playlists', 'custom', 'fun', 'history', 'ranked')    # Other playlists list everything of a kind
HACKS = ('aftermarket', 'hacks', 'homebrew')        # These share the game code of another game
ARTICLES = ('The', 'A', 'An')
TITLE_BYTES = 95


def stem_of(name):
    return name[:name.rindex('.')] if '.' in name[1:] else name


def title_from_name(name):
    """Of a game that is not known. The same as game_name_from_file in the menu."""
    title, depth = '', 0
    for c in stem_of(name).replace('_', ' '):
        if c in '([':
            depth += 1
        elif c in ')]' and depth > 0:
            depth -= 1
        elif depth == 0 and not (c == ' ' and title[-1:] in ('', ' ')):
            title += c
    title = cut(title).rstrip(' ')
    if not title:
        return cut(stem_of(name))
    if ', ' in title:
        before, after = title.split(', ', 1)
        for article in ARTICLES:
            if after == article or after.startswith(article + ' - '):
                return cut(f'{article} {before}{after[len(article):]}')
    return title


def cut(text):
    return text.encode()[:TITLE_BYTES].decode(errors='ignore')


class Game:
    def __init__(self, card, root, relative):
        self.path = name_on_card(relative)
        folder, name = os.path.split(self.path)
        self.stem = stem_of(name)
        self.disk = name.lower().endswith(DISKS)
        self.hack = any(word in folder.lower() for word in HACKS)
        self.code, self.check_code = '\0' * 4, '0' * 16
        full = os.path.join(root, relative)
        self.size = os.path.getsize(full)
        if self.disk:
            with open(full, 'rb') as f:
                f.seek(DISK_CODE_OFFSET)
                code = f.read(4).decode('latin1')
            if len(code) == 4 and code.isascii() and code.isalnum():
                self.code = code
        else:
            self.code, _, self.check_code = read_header(full)

        meta = card.texts.facts(self.code, self.check_code)
        games = card.games
        rom, game = games.find_rom(self.check_code), games.find_code(self.code)
        self.known = bool(meta or rom or game)
        self.group = (game or rom).group if game or rom else None      # In games.idx
        self.series = meta.get('series', '')
        self.genre = meta.get('genre', '')
        self.players = (min(meta.get('least', 1), 255), min(meta['most'], 255)) if meta.get('most') else (0, 0)
        if self.hack:
            meta = card.texts.facts_of_rom(self.code, self.check_code)
        self.title = meta.get('name') or title_from_name(name)
        self.hook = meta.get('hook', '')
        self.publisher = meta.get('publisher', '')
        self.has_developer = 'developer' in meta
        self.developer = meta.get('developer', self.publisher)
        self.year = meta.get('year', 0)
        self.month_day = meta.get('date', (0, 0))
        self.lists = set()
        self.stamp = games.stamp if self.is_as_in(rom, game) else 0

    def homebrew(self):
        return self.code[1:3] == 'ED'

    def is_as_in(self, rom, game):
        """Whether games.idx says the same, so that the menu may bring this up to date when it gets a newer one."""
        return self.facts() == merge_facts(rom, None if self.hack else game, game, self.path)

    def facts(self):
        return self.title, self.hook, self.genre, self.publisher, self.developer, self.series, self.players, self.year, self.month_day

    def preference(self):
        """The best version of a game sorts first."""
        tags = self.stem[len(re.split(r'[(\[]', self.stem)[0]):]
        letter = self.code[3]
        region = 0 if 'USA' in tags or letter == 'E' else 1 if 'T-En' in tags else 2 if 'Europe' in tags or letter == 'P' else 3
        revision = re.search(r'\(Rev (\w+)\)', tags)
        return self.disk, region, '(Beta)' in tags or '(Demo)' in tags, [-ord(c) for c in revision.group(1)] if revision else [0], self.path

    def readable(self):
        return self.preference()[1] < 3 or self.hack


def merge_facts(rom, own, game, path):
    """What the menu writes. A hack shares the kind of game with its original, but not the title."""
    first, kind = rom or own, rom or game
    genre, series, players = (kind.genre, kind.series, kind.players) if kind else ('', '', (0, 0))
    if not first:
        return title_from_name(os.path.basename(path)), '', genre, '', '', series, players, 0, (0, 0)
    return first.title, first.hook, genre, first.publisher, first.developer, series, players, first.year, first.month_day


def find_games(card, root):
    card.texts = GameTexts(card.find)
    card.games = getattr(card, 'games', None) or GamesIndex()
    games = []
    for relative in walk_games(root):
        if os.path.basename(relative).lower() in MENU_FILES or relative.lower().endswith('.d64'):
            continue        # The menu doesn't open these
        try:
            if not has_readable_name(relative):
                raise OSError('its name has characters that are not UTF-8')
            games.append(Game(card, root, relative))
        except OSError as error:
            print(f'Left out {relative}: {error.strerror or error}', file=sys.stderr)
    return games


def find_versions(games):
    """Returns lists of games that are versions of each other."""
    groups, titles = {}, {}
    alone = [game for game in games if game.hack or game.homebrew()]
    others = [game for game in games if not game.hack and not game.homebrew()]
    for game in others:
        if game.group is not None:
            group = groups.setdefault(game.group, [])
            group.append(game)
            titles.setdefault(plain_title(game.title), group)
    for game in others:
        if game.group is None:
            title = plain_title(game.title)
            group = titles.setdefault(title, []) if title else groups.setdefault(game.path, [])
            groups[id(group)] = group
            group.append(game)
    return [[game] for game in alone] + list({id(group): group for group in groups.values()}.values())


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


def find_similar(games, known):
    """For each game the best versions of the games most like it."""
    on_card = {}
    for game in games:
        if game.group is not None and not game.hack and not game.homebrew() and game.best.readable():
            on_card.setdefault(game.group, game.best)
    return [[on_card[k] for k in known.similar[game.group] if k in on_card][:SIMILAR] if game.group is not None else [] for game in games]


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
            text(game.path), text(game.title), text(game.hook), text(shown_genres(game.genre)), text(game.developer),
            game.year, position[id(game.best)], game.code.encode('latin1'), *game.players, game.suggest, game.disk,
            *indexes, *[NONE] * (SIMILAR - len(indexes)))
        facts += FACTS.pack(text(game.genre), text(game.publisher), text(game.series), *game.month_day, KEEP_SUGGEST | (0 if game.has_developer else DEVELOPER_UNKNOWN),
                            game.size & 0xFFFFFFFF, 0, game.stamp)
    strings.extend(bytes(-len(strings) % 4 or 4))
    if len(games) > MAX_GAMES or len(strings) > MAX_TEXTS:
        raise ValueError(f'There are {len(games)} games, and the menu can list {MAX_GAMES} with {MAX_TEXTS} bytes of names. It would show none.')
    body = bytes(records + facts + strings)
    checksum = 0x811C9DC5
    for word, in struct.iter_unpack('>I', body):
        checksum = (checksum ^ word) * 0x01000193 & 0xFFFFFFFF
    return HEADER.pack(MAGIC, FACTS.size, len(games), len(strings), checksum) + body


def is_from_menu(data):
    """The menu wrote this list, or added games to it. Only the menu knows the times of the files."""
    try:
        magic, size, count, _, _ = HEADER.unpack_from(data)
        return magic == MAGIC and size == FACTS.size and any(FACTS.unpack_from(data, HEADER.size + RECORD.size * count + size * i)[7] for i in range(count))
    except struct.error:
        return False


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
    return games, find_similar(games, card.games)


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
            print(f'{game.path}: {game.title} | {game.year} | {shown_genres(game.genre)} | {game.players} | {game.developer} | {game.suggest}'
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

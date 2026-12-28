#!/usr/bin/env python3
"""test_make_list.py PROGRAM [CARD]

Puts games on a card and compares the list that the menu makes (PROGRAM is make_list.c) with the one of make_library_index.py.
Without CARD, a folder with games, it makes cards of its own.
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', '..', 'tools', 'library'))
import games_index                      # noqa: E402
import make_library_index as tool       # noqa: E402

KEEP_SUGGEST = tool.KEEP_SUGGEST
PROGRAM = sys.argv[1]
KNOWN = games_index.GamesIndex()


def swap(data, layouts):
    """The other byte order. Each layout is a struct and how many of them there are. What is left are bytes."""
    out, at = bytearray(), 0
    for layout, count in layouts:
        other = struct.Struct(('<' if layout.format[0] == '>' else '>') + layout.format[1:])
        for _ in range(count):
            out += other.pack(*layout.unpack_from(data, at))
            at += layout.size
    return bytes(out + data[at:])


def with_checksum(data):
    """For the PC, whose words are the other way around."""
    checksum = 0x811C9DC5
    for word, in struct.iter_unpack('<I', data[16:]):
        checksum = (checksum ^ word) * 0x01000193 & 0xFFFFFFFF
    return data[:12] + struct.pack('<I', checksum) + data[16:]


def library_for_pc(data):
    count = tool.HEADER.unpack_from(data)[2]
    return with_checksum(swap(data, [(tool.HEADER, 1), (tool.RECORD, count), (tool.FACTS, count)]))


def games_for_pc(data=None):
    data = data or KNOWN.data
    _, count, groups, _, _ = games_index.HEADER.unpack_from(data)
    numbers = struct.Struct(f'>{games_index.SIMILAR}H')
    return with_checksum(swap(data, [(games_index.HEADER, 1), (games_index.ENTRY, count), (numbers, groups)]))


STAMP = struct.unpack_from('<I', games_for_pc(), 12)[0]


def read_list(data, order='>'):
    header, record, fact = (struct.Struct(order + s.format[1:]) for s in (tool.HEADER, tool.RECORD, tool.FACTS))
    _, size, count, text_size, _ = header.unpack_from(data)
    assert size == fact.size and len(data) == 16 + (64 + size) * count + text_size
    texts = data[-text_size:]

    def text(offset):
        return texts[offset:texts.index(b'\0', offset)].decode()

    records = [record.unpack_from(data, 16 + 64 * i) for i in range(count)]
    assert [r[0] for r in records] == sorted({r[0] for r in records})
    paths = [text(r[2]) for r in records]
    games = {}
    for i, r in enumerate(records):
        f = fact.unpack_from(data, 16 + 64 * count + size * i)
        games[paths[i]] = {
            'key': r[0], 'check_code': r[1], 'title': text(r[3]), 'hook': text(r[4]), 'genres': text(r[5]), 'developer': text(r[6]), 'year': r[7],
            'best': paths[r[8]], 'code': r[9], 'players': r[10:12], 'suggest': r[12], 'disk': r[13], 'similar': [paths[k] for k in r[14:] if k != tool.NONE],
            'genre': text(f[0]), 'publisher': text(f[1]), 'series': text(f[2]), 'date': f[3:5], 'flags': f[5], 'size': f[6], 'time': f[7], 'stamp': f[8]}
    return games


def make(files, *options, card='fat', cluster=4096, result=True):
    """What the menu makes of the files {path: bytes}."""
    with tempfile.TemporaryDirectory() as folder:
        files, name, out = {'menu/': b'', **files}, os.path.join(folder, 'files'), os.path.join(folder, 'result')
        folders = {path[:i + 1] for path in files for i, c in enumerate(path) if c == '/'}
        lower = {}
        with open(name, 'wb') as f:
            for path in sorted(folders):
                if lower.setdefault(path.lower(), path) == path:
                    f.write(struct.pack('<II', len(path.encode()), 0) + path.encode())
            for path, data in files.items():
                if path[-1] != '/':
                    f.write(struct.pack('<II', len(path.encode()), len(data)) + path.encode() + data)
        done = subprocess.run([PROGRAM, name, out, card, str(cluster), *options], capture_output=True, text=True, env={**os.environ, 'ASAN_OPTIONS': 'detect_leaks=1'})
        print('  ' + done.stdout.replace('\n', '\n  ').rstrip())
        make.output = done.stdout
        assert done.returncode == 0, done.stderr[-3000:]
        with open(out, 'rb') as f:
            data = f.read()
        return data if not result else read_list(data, '<') if data else {}


def make_with_tool(files):
    with tempfile.TemporaryDirectory() as folder:
        for path, data in files.items():
            full = os.path.join(folder, path)
            os.makedirs(os.path.dirname(full), exist_ok=True)
            if path[-1] != '/':
                with open(full, 'wb') as f:
                    f.write(data)
        # The tool reads texts from the card. The menu has them in games.idx.
        return tool.write_index(*tool.build(folder, [TEXTS]))


def compare(menu, pc, skip=()):
    assert menu.keys() == pc.keys(), (sorted(menu.keys() - pc.keys())[:5], sorted(pc.keys() - menu.keys())[:5])
    skip = {'suggest', 'time', 'stamp', *skip}
    wrong = [(path, name, menu[path][name], pc[path][name], pc[path]['code'], hex(pc[path]['check_code'])) for path in pc for name in pc[path]
             if name not in skip and (menu[path][name] & ~KEEP_SUGGEST if name == 'flags' else menu[path][name])
             != (pc[path][name] & ~KEEP_SUGGEST if name == 'flags' else pc[path][name])]
    assert not wrong, f'{len(wrong)} are different:\n' + '\n'.join(map(str, wrong[:10]))


def rom(code, check_code, order='big', size=64):
    data = bytearray(max(size + -size % 4, 64))
    data[:4] = b'\x80\x37\x12\x40'
    data[0x10:0x18] = struct.pack('>Q', check_code)
    data[0x3B:0x3F] = code
    if order == 'swapped':
        data[0::2], data[1::2] = data[1::2], data[0::2]
    elif order == 'little':
        data[0::4], data[1::4], data[2::4], data[3::4] = data[3::4], data[2::4], data[1::4], data[0::4]
    return bytes(data[:size])


def disk(code):
    return bytes(tool.DISK_CODE_OFFSET) + code + bytes(100)


CODES = sorted(entry.code.encode() for entry in KNOWN.entries if len(entry.code) == 4)
ROMS = sorted(entry.key for entry in KNOWN.entries if len(entry.code) != 4)
NAMES = ['Kart', 'Super Mario 64', 'Zelda, The - Majora', 'Pokémon', 'ドラえもん', 'a_b_c', 'Game & Co. [!]', 'No (Un', "Won't", '..x', '(only)', '#1', 'Name' * 50,
         'é' * 60, 'x' * 94 + 'é', 'Tetris 64', 'tetris-64', '  two  spaces', 'Best Game, A', 'DMPJ', 'NUD-DMPJ-JPN']
TAGS = ['', ' (USA)', ' (Europe)', ' (Japan)', ' (USA) (Rev 1)', ' (USA) (Rev A)', ' (USA) (Rev 10)', ' (Japan) [T-En by X]', ' (USA) (Beta)', ' [b1]', ' (Europe) (Demo)']
FOLDERS = ['', 'USA/', 'Europe/Sub folder/', 'Hacks/', 'My Homebrew games/', 'N64 - Aftermarket/USA/', 'ハック/', 'a/b/c/d/', '64DD/', 'usa2/', '.hidden/', 'saves/']


def random_card(seed, count):
    choice = random.Random(seed)
    files = {}
    names = set()
    while len(files) < count:
        ending = choice.choice(['.z64'] * 6 + ['.n64', '.v64', '.rom', '.Z64', '.ndd', '.d64', '.txt', '.nes'])
        name = choice.choice(NAMES + [f'Game {choice.randrange(count)}'] * 10) + choice.choice(TAGS)
        path = choice.choice(FOLDERS) + name + ending
        if path.lower() in names or len(name + ending) > 250:
            continue
        names.add(path.lower())
        code = choice.choice(CODES) if choice.random() < 0.8 else bytes(choice.choice(b'NCZE\0 \xff1') for _ in range(4))
        code = code[:3] + choice.choice([code[3:], b'J', b'P', b'E'])
        code = b'NEDE' if choice.random() < 0.05 else code
        if ending == '.ndd':
            files[path] = disk(code) if len(files) % 5 == 0 else bytes(choice.randrange(3000))
        else:
            check_code = choice.choice(ROMS) if ROMS and choice.random() < 0.1 else choice.choice([0, 5, choice.getrandbits(64)])
            size = choice.choice([0, 1, 20, 63, 64, 65, 600, 4096, 5000, 9000])
            files[path] = rom(code, check_code, choice.choice(['big', 'swapped', 'little']), size)
    return files


GAMES = {'menu/games.idx': games_for_pc()}
with tempfile.TemporaryDirectory() as TEXTS:
    os.makedirs(os.path.join(TEXTS, 'menu'))
    pack = games_index.game_data.pack(games_index.game_data.Games())
    with open(os.path.join(TEXTS, 'menu', 'texts.pack'), 'wb') as f:
        f.write(pack)

    if len(sys.argv) > 2:
        root, files = sys.argv[2], {}
        for folder, _, names in os.walk(root):
            for name in names:
                path = os.path.relpath(os.path.join(folder, name), root).replace(os.sep, '/')
                if not path.startswith('menu/'):
                    with open(os.path.join(folder, name), 'rb') as f:
                        files[path] = f.read()
        pc = make_with_tool(files)
        for options in ({'cluster': 32768}, {'card': 'exfat', 'cluster': 32768}):
            compare(make({**files, **GAMES}, **options), read_list(pc))
        print('ok, the same list')
        sys.exit()

    for seed in range(12):
        files = random_card(seed, 300)
        cards = [('fat', 512, []), ('exfat', 4096, []), ('fat', 4096, ['fragmented']), ('exfat', 512, ['fragmented']), ('fat', 32768, ['4mb'])]
        card, cluster, options = cards[seed % len(cards)]
        compare(make({**files, **GAMES}, *options, card=card, cluster=cluster), read_list(make_with_tool(files)))
    print('ok, random cards')

    # Everything that can fail, with and without an old list
    files = {**random_card(20, 60), **GAMES}
    print(make({**files}, 'faults', cluster=512) and 'ok, power cuts and errors with the first list')
    first = make(files, result=False)
    del files[next(path for path in files if path.endswith('.z64') and path in read_list(first, '<'))]
    files['USA/New.z64'] = rom(b'NSME', 5)
    for card, cluster in (('fat', 512), ('exfat', 4096)):
        make({**files, 'menu/library.idx': first}, 'faults', card=card, cluster=cluster)
        make({**files, 'menu/library.idx': first}, 'badfile', card=card, cluster=cluster)
    print('ok, power cuts, errors, wrong data and full cards with an old list')

    # Discover is open while the games come in.
    for seed in range(30, 34):
        make({**random_card(seed, 300), **GAMES}, 'discover', 'slowly', card='exfat')
    older = random_card(34, 40)
    make({**random_card(35, 300), **older, **GAMES, 'menu/library.idx': make({**older, **GAMES}, result=False)}, 'discover', 'slowly')
    print('ok, Discover while the list grows')

    # A list from the PC keeps its suggestions and what only the PC knows.
    files = random_card(21, 200)
    pc = make_with_tool(files)
    count = tool.HEADER.unpack_from(pc)[2]
    changed = bytearray(pc)
    for i in range(count):
        changed[16 + 64 * i + 46] = i % 251 + 1     # Suggest
    values = {path: game['suggest'] for path, game in read_list(bytes(changed)).items()}
    assert len(set(values.values())) > 50
    for facts_size in (28, 16, 0):
        at = 16 + 64 * count
        facts = b''.join(changed[at + 28 * i:at + 28 * i + facts_size] for i in range(count))
        old = bytes(changed[:4]) + struct.pack('>H', facts_size) + bytes(changed[6:at]) + facts + bytes(changed[at + 28 * count:])
        layout = [(tool.HEADER, 1), (tool.RECORD, count)] + [(struct.Struct('>IIIBBH'), count)] * (facts_size == 16) + [(tool.FACTS, count)] * (facts_size == 28)
        old = with_checksum(swap(old, layout))
        assert {path: game['suggest'] for path, game in make({**files, **GAMES, 'menu/library.idx': old}).items()} == values
        # Also after a game was moved, another one deleted and a third one added
        moved, gone = [path for path, game in read_list(pc).items() if game['check_code'] > 5][:2]
        new = {**{path: data for path, data in files.items() if path not in (moved, gone)}, 'USA/moved here.z64': files[moved], 'USA/new.z64': rom(b'NZZE', 77)}
        games = make({**new, **GAMES, 'menu/library.idx': old})
        assert games['USA/moved here.z64']['suggest'] == values[moved] and gone not in games and moved not in games
        assert all(game['suggest'] == values[path] for path, game in games.items() if path in values)
        compare(games, read_list(make_with_tool(new)))
        make({**new, **GAMES, 'menu/library.idx': old}, 'memory', card='exfat' if facts_size == 16 else 'fat')
    print('ok, an old list keeps its suggestions, also without memory at each allocation')

    # Another game in a file with the same name
    files = {**random_card(22, 100), 'USA/Kart.z64': rom(b'NKTE', 5), 'USA/Zelda.z64': rom(b'NZLE', 6)}
    first = make({**files, **GAMES}, result=False)
    files['USA/Kart.z64'] = rom(b'NSME', 7, size=4000)
    games = make({**files, **GAMES, 'menu/library.idx': first})
    compare(games, read_list(make_with_tool(files)))
    assert games['USA/Kart.z64']['title'] == 'Super Mario 64'

    # A newer games.idx brings its texts, but not to games that a PC knows more about.
    newer = KNOWN.data.replace(b'Super Mario 64\0', b'Super Mario 46\0')
    games = make({**files, 'menu/games.idx': games_for_pc(newer), 'menu/library.idx': first})
    assert games['USA/Kart.z64']['title'] == 'Super Mario 46'
    # Without games.idx, new games only get a title and nothing else changes.
    games = make({**files, 'USA/Mario Kart (USA).z64': rom(b'NKTE', 9), 'menu/library.idx': first})
    assert games['USA/Mario Kart (USA).z64']['title'] == 'Mario Kart' and games['USA/Zelda.z64'] == read_list(first, '<')['USA/Zelda.z64'] | {
        'best': games['USA/Zelda.z64']['best'], 'similar': games['USA/Zelda.z64']['similar']}
    print('ok, changed files')

    # An error of the card at each read, also in the middle of a folder and at the start.
    files = {f'USA/Game number {i}.z64': rom(CODES[i * 7], i) for i in range(60)} | {'EU/Other.z64': rom(b'NKTP', 99)}
    first = make({**files, **GAMES}, cluster=512, result=False)
    for card in ('fat', 'exfat'):
        make({**files, **GAMES, 'menu/library.idx': first}, 'unreadable', card=card, cluster=512)
    print('ok, nothing is lost when the card can not be read')
    files['USA/New.z64'] = rom(b'NSME', 5)
    make({**files, **GAMES}, 'changes', cluster=512)
    make({**files, **GAMES, 'menu/library.idx': first}, 'changes', cluster=512)
    print('ok, games.idx changes while it is used')

    # What is in a damaged folder is not gone.
    files = {f'USA/Game number {i}.z64': rom(CODES[i * 7], i) for i in range(60)} | {'EU/Other.z64': rom(b'NKTP', 99)}
    first = make({**files, **GAMES}, cluster=512, result=False)
    assert make({**files, **GAMES, 'menu/library.idx': first, 'New.z64': rom(b'NZLE', 98)}, 'damaged=/USA', cluster=512).keys() == {*files, 'New.z64'}
    # Also when it was moved there, and the menu searches again.
    moved = {'EU/USA moved.z64': files['EU/Other.z64'], **files}
    first = make({**moved, **GAMES}, cluster=512, result=False)
    assert make({**files, **GAMES, 'menu/library.idx': first}, 'damaged=/USA', 'again', cluster=512).keys() >= {*moved}

    # Too many games, or too little memory: as many as fit.
    files = {f'{i % 20}/Game number {i}.z64': rom(CODES[i % len(CODES)], i + 6) for i in range(8192)}
    pc = read_list(make_with_tool(files))
    compare(make({**files, **GAMES}, card='exfat'), pc)
    assert len(make({**files, **GAMES, 'one more.z64': rom(b'NKTE', 1)}, card='exfat')) == 8192
    print('ok, 8192 games')
    # games.idx doesn't fit. Then nothing is added, and the old list stays.
    first = make({'USA/Kart.z64': files['0/Game number 0.z64'], **GAMES}, result=False)
    assert make({**files, **GAMES, 'menu/library.idx': first}, '4mb', 'memory=100000', card='exfat', result=False) == first
    # That list is not too large, so nobody should delete it.
    assert 'Turn off the music' in make.output and 'Delete' not in make.output
    print('ok, too little memory')

    # Without an Expansion Pak a list can have 168 KB. The menu never saves one that the next start doesn't load.
    limit, all_paths = 168 * 1024, [f'USA/Game number {i:04d} of a card.z64' for i in range(1500)]
    shorter = bytearray(KNOWN.data)
    texts_at = games_index.HEADER.size + len(KNOWN.entries) * games_index.ENTRY.size
    texts_at = len(shorter) - games_index.HEADER.unpack_from(shorter)[3]
    for at in range(texts_at + 40, len(shorter) - 1, 40):
        shorter[at] = 0

    def list_of(size, known, facts_size):
        """A card and its list, which has this size in this format."""
        files, low, high = {}, 1, len(all_paths)

        def build(count, extra=0):
            card = {path: rom(CODES[i * 7 % len(CODES)], i + 6) for i, path in enumerate(all_paths[:count])}
            card['USA/x' + 'x' * extra + '.z64'] = rom(b'NZZE', 5)
            data = make({**card, 'menu/games.idx': known}, result=False)
            return card, data, len(data) - 16 - (28 - facts_size) * (count + 1)
        while high - low > 1:
            middle = (low + high) // 2
            low, high = (middle, high) if build(middle)[2] <= size else (low, middle)
        files, data, now = build(low)
        for extra in range(min(size - now, 220), 0, -1):
            files, data, now = build(low, extra)
            if now <= size:
                break       # Whole words, so this can take a few
        if facts_size == 16:
            count = struct.unpack_from('<H', data, 6)[0]
            at = 16 + 64 * count
            facts = b''.join(data[at + 28 * i:at + 28 * i + 16] for i in range(count))
            data = with_checksum(data[:4] + struct.pack('<H', 16) + data[6:at] + facts + data[at + 28 * count:])
        return files, data

    newer = games_for_pc(KNOWN.data.replace(b'Super Mario 64\0', b'Super Mario 46\0'))
    for facts_size in (16, 28):
        for size in (140, 154, 160, 167, 168, 168.1, 169):
            files, first = list_of(int(size * 1024), games_for_pc(bytes(shorter)), facts_size)
            count = struct.unpack_from('<H', first, 6)[0]
            fits = len(first) - 16 + (28 - facts_size) * count <= limit
            for known in (games_for_pc(bytes(shorter)), newer, games_for_pc()):
                now = first
                for start in range(3):
                    before = now
                    now = make({**files, 'menu/games.idx': known, 'menu/library.idx': now}, '4mb', result=False)
                    assert make.output.startswith(f'{count if fits else 0} games, 0 gone'), make.output
                    # Longer texts can be too much for the list. Then the old one stays, and the menu says so.
                    is_told = 'some left out' in make.output
                    assert now == before if is_told else fits
                    assert is_told or start > 0 or known == games_for_pc(bytes(shorter)) or now != before
                    assert ('Delete library.idx' in make.output) != fits
                    assert now == first if not fits else len(now) - 16 <= limit or now == first
            print(f'ok, {size} KB of an N64 with {facts_size} bytes of facts, {count} games, ' + ('loaded' if fits else 'refused'))

    # A full list takes no new games, but those that are in it still get other texts. No text is longer here.
    other = games_for_pc(bytes(shorter[:texts_at]) + bytes(shorter[texts_at:]).swapcase())
    same = games_for_pc(bytes(shorter))
    files, first = list_of(165 * 1024, same, 28)
    more = {f'{folder}/New {i}.z64': rom(b'NYYE', 9000 + i) for i in range(3) for folder in 'AZ'}
    now = make({**more, **files, 'menu/games.idx': other, 'menu/library.idx': first}, '4mb', result=False)
    assert 'some left out' in make.output and len(now) == len(first) and now != first and b'/New ' not in now
    print('ok, other texts for a full list')

    # The old texts count until the next start, also after another page needed the memory. Then there is room for the new game.
    # Some games without other texts are between, so that one of the pauses comes after the last text.
    files, _ = list_of(146 * 1024, same, 28)
    files |= {f'B/Unknown game {i}.z64': rom(b'NYYE', 8000 + i) for i in range(130)}
    first = make({**files, 'menu/games.idx': same}, result=False)
    files = {**files, 'A/New.z64': rom(b'NYYE', 9000), 'menu/games.idx': other}
    assert b'A/New.z64' not in make({**files, 'menu/library.idx': first}, '4mb', 'once', result=False)
    polls = int(make.output.split(' polls')[0].split()[-1])
    for tenth in range(1, 10):
        now = make({**files, 'menu/library.idx': first}, '4mb', 'once', f'pause={polls * tenth // 10}', result=False)
        assert 'some left out' not in make.output and now != first
        assert b'A/New.z64' in make({**files, 'menu/library.idx': now}, '4mb', result=False)
    print('ok, stopped while the texts change')

    # One word more than fits, because of one longer text. The zeros at the end count, too.
    files, _ = list_of(limit, same, 28)
    name = next(path for path in files if path.startswith('USA/x'))
    rest = {path: data for path, data in files.items() if path != name}
    tried = 0
    for longer in range(1, 9):
        files = {**rest, name.replace('.z64', 'x' * longer + '.z64'): rom(b'NZZE', 5)}
        data = make({**files, 'menu/games.idx': same}, result=False)
        if len(data) - 16 != limit + 4:
            continue
        texts = {text for text in data[-struct.unpack_from('<I', data, 8)[0]:].split(b'\0') if len(text) > 12}
        text = next(text for text in sorted(texts) if b'\0' + text + b'\0' in shorter)
        cut = games_for_pc(bytes(shorter).replace(b'\0' + text + b'\0', b'\0' + text[:-8] + bytes(9)))
        first = make({**files, 'menu/games.idx': cut}, result=False)
        assert len(first) - 16 <= limit
        assert make({**files, 'menu/games.idx': same, 'menu/library.idx': first}, '4mb', result=False) == first
        assert 'some left out' in make.output
        tried += 1
    assert tried
    print('ok, a list that is one word too long')

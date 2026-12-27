#!/usr/bin/env python3
"""make_manuals.py CARD SOURCE...

Makes manuals for the menu, in CARD/menu/manuals, from PDFs, CBZ or ZIP files with pictures, and folders of pictures.
A SOURCE can also be a folder with many of those. Each one goes to the game on the card with the same name. A name that is only
similar is shown, and nothing is made for it until you say which game it is.

    make_manuals.py D:/ Manuals/                                all manuals in a folder
    make_manuals.py D:/ scan.pdf --game "Super Mario 64"        one manual, for this game. More sources are added at its end.

A manual in the older form, a folder menu/metadata/N/S/M/E/manual, is a SOURCE too. The original scan makes a sharper one.

Needs ImageMagick (magick or convert), and pdftoppm from Poppler for PDFs. The sources are only read.
"""
import argparse
import array
import concurrent.futures
import contextlib
import difflib
import functools
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'covers'))
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'library'))
from make_cover_pack import Card                    # noqa: E402
from make_library_index import find_games           # noqa: E402

# Same as in manual_file.c
MAGIC, VERSION = 0x4D414E4C, 1      # "MANL"
HEADER = struct.Struct('>IHHII')
PICTURE = struct.Struct('>IHH')
SECTOR = 512
SHEETS_MAX = 200
SIZE_MAX = 1024
BLOCK, QUARTER = 64, 32

SCREEN = 576, 432                   # What every TV shows of the picture
SCAN_SIZE = 1400                    # Long side of a page of a PDF, a bit more than is kept
SPREAD = 1.15                       # Wider than this is two pages
TRIM_MAX = 0.12                     # Never cut more of an empty margin than this
IMAGES = ('.png', '.jpg', '.jpeg', '.jpe', '.gif', '.bmp', '.tif', '.tiff', '.webp')
ARCHIVES = ('.cbz', '.zip')
PLAYLIST = 'Playlists/Games with a manual.m3u'
MADE_BY = '# Made by make_manuals.py'      # In the playlist. make_library_index.py leaves it out.
REGIONS = {'usa': 'EA', 'europe': 'PXY', 'japan': 'JA', 'germany': 'D', 'france': 'F', 'spain': 'S', 'italy': 'I', 'australia': 'U'}
# ImageMagick finds out by itself what is in a file, and can do a lot more than read pictures. So it is always told the kind.
KINDS = ((b'\x89PNG', 'png'), (b'\xff\xd8\xff', 'jpeg'), (b'GIF8', 'gif'), (b'BM', 'bmp'), (b'II*\0', 'tiff'), (b'MM\0*', 'tiff'), (b'P6', 'ppm'))


class Problem(Exception):
    pass


def find_magick():
    for name in ('magick', 'convert'):
        path = shutil.which(name)
        if path and 'system32' not in path.lower():     # Windows has another convert
            return path
    raise SystemExit('ImageMagick is missing. Install it from imagemagick.org, or as the package "imagemagick".')


def run(command):
    result = subprocess.run(command, capture_output=True)
    if result.returncode:
        raise Problem(result.stderr.decode(errors='replace').strip()[:300] or f'{command[0]} failed')
    return result.stdout


# Pictures

def kind_of(path):
    with open(path, 'rb') as f:
        start = f.read(12)
    if start[:4] == b'RIFF' and start[8:] == b'WEBP':
        return 'webp'
    return next((kind for magic, kind in KINDS if start.startswith(magic)), None)


def natural(name):
    """Sorts page 10 after page 9."""
    return [int(part) if part.isdigit() else part.lower() for part in re.split(r'(\d+)', name)]


def is_older(path):
    return os.path.isfile(os.path.join(path, 'manifest.ini'))


def older_code(path):
    """The game code of the folder N/S/M/E/manual."""
    return ''.join(os.path.abspath(path).replace('\\', '/').split('/')[-5:-1])


def is_image(name):
    return name.lower().endswith(IMAGES) and not os.path.basename(name).startswith('.') and '__MACOSX' not in name


def unpack_native(path, out):
    """Turns a page of an older manual into a picture that ImageMagick reads."""
    with open(path, 'rb') as f:
        data = f.read()
    magic, width, height, size = struct.unpack_from('>IIII', data)
    if magic != 0x4E494D47 or size != width * height * 2 or len(data) < 16 + size:
        raise Problem(f'{path} is damaged')
    colors = struct.unpack_from(f'>{width * height}H', data, 16)
    with open(out, 'wb') as f:
        f.write(b'P6 %d %d 255\n' % (width, height) + b''.join(map(unpack_color, colors)))


@functools.lru_cache(None)
def unpack_color(color):
    return bytes((color >> shift & 31) * 255 // 31 for shift in (11, 6, 1))


def get_older_scans(folder, work):
    with open(os.path.join(folder, 'manifest.ini'), encoding='utf-8', errors='replace') as f:
        keys = dict(re.findall(r'^(\w+)\s*=\s*(\S.*?)\s*$', f.read(), re.M))
    pages = os.path.join(folder, keys.get('pages_dir', 'pages'))
    sharper = os.path.join(folder, keys.get('zoom_dir', keys.get('pages_dir', 'pages')))
    scans = []
    for name in sorted(name for name in os.listdir(pages) if name.endswith('.nimg')):
        scans.append(os.path.join(work, name + '.ppm'))
        own = os.path.join(sharper, name)
        unpack_native(own if os.path.isfile(own) else os.path.join(pages, name), scans[-1])
    return scans


def get_scans(source, work):
    """Returns the pages of a source as picture files in the folder `work`, in order."""
    if is_older(source):
        return get_older_scans(source, work)
    if os.path.isdir(source):
        scans = []
        for name in sorted(filter(is_image, os.listdir(source)), key=natural):
            scans.append(os.path.join(work, f'{len(scans):04}'))
            shutil.copyfile(os.path.join(source, name), scans[-1])
        return scans
    if source.lower().endswith(ARCHIVES):
        scans = []
        with zipfile.ZipFile(source) as archive:
            for name in sorted(filter(is_image, archive.namelist()), key=natural):
                scans.append(os.path.join(work, f'{len(scans):04}'))
                with archive.open(name) as packed, open(scans[-1], 'wb') as out:
                    shutil.copyfileobj(packed, out)
        return scans
    # One more than possible, to notice that there are too many
    run(['pdftoppm', '-l', str(SHEETS_MAX + 1), '-scale-to', str(SCAN_SIZE), os.path.abspath(source), os.path.join(work, 'page')])
    return [os.path.join(work, name) for name in sorted(os.listdir(work), key=natural)]


def fit(width, height, box_width, box_height):
    """Returns the largest size in the box. Lines have whole 8 bytes, as the console needs them."""
    scale = min(box_width / width, box_height / height)
    return max(16, int(width * scale + 0.5) // 16 * 16), max(1, min(box_height, round(height * scale)))


def encode(magick, scan, box, size):
    """Returns a part of a scan as the menu draws it: size and data. Each quarter of a block has its own 16 colors.

    The dither is for flat areas. Without it, the quarters round to different colors of the console and their edges show.
    """
    x, y, width, height = box
    w, h = size
    lines = -(-h // BLOCK) * BLOCK
    data = run([magick, scan + '[0]', '-auto-orient', '-colorspace', 'sRGB', '-background', 'white', '-alpha', 'remove', '-alpha', 'off',
                '-crop', f'{width}x{height}+{x}+{y}', '+repage', '-resize', f'{w}x{h}!', '-extent', f'{w}x{lines}', '-depth', '8', '-ordered-dither', 'o4x4,32',
                '-crop', f'{QUARTER}x{QUARTER}', '+repage', '-dither', 'None', '-colors', '16', '-depth', '8', 'rgba:-'])
    if len(data) != w * lines * 4:
        raise Problem(f'{magick} returned something else than the picture')
    pixels = array.array('I', data)
    columns = -(-w // BLOCK)
    strips, at = [], 0
    for _ in range(0, lines, BLOCK):
        palettes = [b''] * (columns * 4)
        rows = [[] for _ in range(BLOCK)]
        for down in range(2):
            for column in range(0, w, QUARTER):
                wide = min(QUARTER, w - column)
                part = pixels[at:at + wide * QUARTER]
                at += wide * QUARTER
                colors = sorted(set(part))
                number = {color: i for i, color in enumerate(colors)}
                quarter = column // QUARTER
                palettes[quarter // 2 * 4 + down * 2 + quarter % 2] = b''.join(map(pack_color, colors))
                indices = bytes(map(number.__getitem__, part))
                packed = bytes(a << 4 | b for a, b in zip(indices[::2], indices[1::2]))
                for line in range(QUARTER):
                    rows[down * QUARTER + line].append(packed[line * wide // 2:(line + 1) * wide // 2])
        strips += [palette.ljust(32, b'\0') for palette in palettes] + sum(rows, [])
    return size, b''.join(strips)


@functools.lru_cache(None)
def pack_color(color):
    r, g, b, _ = color.to_bytes(4, sys.byteorder)
    return struct.pack('>H', to5(r) << 11 | to5(g) << 6 | to5(b) << 1 | 1)


def to5(value):
    return (value * 31 + 127) // 255


def trim(magick, scan, box):
    """Leaves out empty margins, so that the text gets larger."""
    x, y, width, height = box
    found = run([magick, scan + '[0]', '-auto-orient', '-crop', f'{width}x{height}+{x}+{y}', '+repage', '-fuzz', '12%', '-format', '%@', 'info:'])
    match = re.match(rb'(\d+)x(\d+)([+-]\d+)([+-]\d+)', found)
    if not match:
        return box
    w, h, left, top = map(int, match.groups())
    gap = width // 60
    x0, x1 = left - gap, left + w + gap
    y0, y1 = top - gap, top + h + gap
    x0, x1 = min(max(x0, 0), int(width * TRIM_MAX)), max(min(x1, width), width - int(width * TRIM_MAX))
    y0, y1 = min(max(y0, 0), int(height * TRIM_MAX)), max(min(y1, height), height - int(height * TRIM_MAX))
    return x + x0, y + y0, x1 - x0, y1 - y0


def make_sheet(magick, single, scan, number):
    """Returns the whole sheet as it fits on the screen, and its pages as wide as the screen."""
    kind = kind_of(scan)
    if not kind:
        raise Problem(f'page {number} is not a picture')
    scan = f'{kind}:{scan}'
    size = run([magick, scan + '[0]', '-auto-orient', '-format', '%w %h', 'info:']).split()
    width, height = int(size[0]), int(size[1])
    halves = [(0, 0, width, height)]
    if width > height * SPREAD and not single:
        middle = width // 2
        halves = [(0, 0, middle, height), (middle, 0, width - middle, height)]
    pictures = [encode(magick, scan, (0, 0, width, height), fit(width, height, *SCREEN))]
    for box in halves:
        box = trim(magick, scan, box)
        pictures.append(encode(magick, scan, box, fit(box[2], box[3], SCREEN[0], SIZE_MAX)))
    return pictures


@contextlib.contextmanager
def replacing(path):
    """Opens a file that takes the place of another one when it is complete."""
    try:
        with open(path + '.tmp', 'wb') as f:
            yield f
            f.flush()
            os.fsync(f.fileno())
        os.replace(path + '.tmp', path)
    except BaseException:
        with contextlib.suppress(OSError):
            os.remove(path + '.tmp')
        raise


def pad(data, size):
    return data + bytes(-len(data) % size)


def pack_manual(sheets):
    """sheets: for each one up to three pictures, as size and data"""
    offset = len(pad(bytes(HEADER.size + len(sheets) * 3 * PICTURE.size), SECTOR))
    table, pictures = b'', []
    for sheet in sheets:
        for (width, height), data in sheet:
            table += PICTURE.pack(offset, width, height)
            pictures.append(pad(data, SECTOR))
            offset += len(pictures[-1])
        table += bytes(PICTURE.size * (3 - len(sheet)))
    checksum = 0x811C9DC5
    for word, in struct.iter_unpack('>I', table):
        checksum = (checksum ^ word) * 0x01000193 & 0xFFFFFFFF
    return b''.join([pad(HEADER.pack(MAGIC, VERSION, len(sheets), len(table), checksum) + table, SECTOR)] + pictures)


def write_manual(path, sheets):
    data = pack_manual(sheets)
    with replacing(path) as f:
        f.write(data)
    return len(data)


def make_manual(magick, pool, sources, path, single):
    with tempfile.TemporaryDirectory(prefix='manual') as work:
        scans = []
        for i, source in enumerate(sources):
            os.mkdir(os.path.join(work, str(i)))
            found = get_scans(source, os.path.join(work, str(i)))
            if not found:
                raise Problem(f'no pages found in {source}')
            scans += found
        if len(scans) > SHEETS_MAX:
            raise Problem(f'{len(scans)} pages are too many, {SHEETS_MAX} are possible')
        sheets = list(pool.map(functools.partial(make_sheet, magick, single), scans, range(1, len(scans) + 1)))
        return len(sheets), write_manual(path, sheets)


# Which game

def words(name):
    """The words of a name, without the tags in brackets. They are sorted, because "007 - GoldenEye" is also "GoldenEye 007"."""
    name = re.sub(r'\([^)]*\)|\[[^]]*\]', ' ', name).lower().replace('&', ' and ')
    name = re.sub(r"['.]", '', name)
    return tuple(sorted(w for w in re.findall(r'[^\W\d_]+|\d+', name) if w not in ('the', 'a', 'an')))


def regions(name):
    """The letters for the regions in a file name, as in a game code."""
    tags = ' '.join(re.findall(r'\(([^)]*)\)', name)).lower()
    return set(''.join(letters for word, letters in REGIONS.items() if re.search(rf'\b{word}\b', tags)))


def original_first(game):
    """Sorts the versions of a game. A translation has the code of another region, and can be another game with the same name."""
    return '[T-' in game.stem, game.preference()


class Library:
    def __init__(self, root):
        self.games = [g for g in find_games(Card([root]), root) if not g.disk]
        self.by_words = {}
        for game in self.games:
            for name in {words(game.stem), words(game.title)}:
                self.by_words.setdefault(name, []).append(game)

    def choose(self, games, name):
        """Of the versions of a game, one from the region of the manual."""
        wanted = regions(name)
        return min(games, key=lambda g: (g.hack, bool(wanted) and g.code[3] not in wanted, original_first(g)))

    def find(self, name):
        """Returns the game with this name, and if there is none, similar ones."""
        exact = self.by_words.get(words(name))
        if exact and words(name):
            return self.choose(exact, name), []
        numbers = [w for w in words(name) if w.isdigit()]       # A manual for part 2 is not for part 3
        known = {' '.join(w): w for w in self.by_words if w and [n for n in w if n.isdigit()] == numbers}
        close = difflib.get_close_matches(' '.join(words(name)), known, 3, 0.6)
        mine = set(words(name))
        close += [text for text, w in known.items() if text not in close and len(w) > 1 and (mine >= set(w) or mine and mine <= set(w))]
        return None, [self.choose(self.by_words[known[text]], name) for text in close[:4]]

    def find_code(self, code):
        games = [g for g in self.games if g.code == code and not g.hack and not g.homebrew()]
        return min(games, key=original_first) if games else None

    def find_given(self, name):
        """The game for --game: a game code, a file, or a name."""
        game = self.find_code(name.upper())
        if game:
            return game
        for game in self.games:
            if os.path.basename(name).lower() == os.path.basename(game.path).lower():
                return game
        game, similar = self.find(name)
        if not game:
            raise SystemExit(f'No game with the name "{name}".' + ''.join(f'\n  similar: {g.stem}' for g in similar))
        return game


def manual_name(game):
    """The menu finds a manual by the game code in brackets, or by the name of the game's file."""
    if game.homebrew() or game.hack or not re.fullmatch(r'[A-Z0-9]{4}', game.code):
        return game.stem + '.manual'
    title = re.sub(r'\s+', ' ', re.sub(r'[<>:"/\\|?*\x00-\x1f]', ' ', game.title)).strip(' .')
    return f'{title} ({game.code}).manual'


def has_older(folder):
    return any('manifest.ini' in names for _, _, names in os.walk(folder))


def find_sources(paths):
    """Folders that have pictures are one manual, other folders are searched. The pictures in menu/metadata are no manuals."""
    for path in paths:
        if os.path.isfile(path):
            yield path
        elif is_older(path):
            yield path
        elif os.path.isdir(path):
            try:
                names = sorted(os.listdir(path), key=natural)
            except OSError as error:
                print(f'{path}: {error.strerror}')
                continue
            is_metadata = '/menu/metadata/' in os.path.abspath(path).replace('\\', '/').lower() + '/'
            if any(map(is_image, names)) and not is_metadata and not has_older(path):
                yield path
                continue
            for name in names:
                full = os.path.join(path, name)
                if not name.startswith('.') and (os.path.isdir(full) or name.lower().endswith(ARCHIVES + ('.pdf',))):
                    yield from find_sources([full])
        else:
            raise SystemExit(f'{path} is not there.')


def source_name(source):
    if is_older(source):
        return f'older manual {older_code(source)}'
    name = os.path.basename(os.path.abspath(source))
    return name if os.path.isdir(source) else os.path.splitext(name)[0]


def rank(source, game):
    """Of two manuals for a game, the one with the lower rank is better: from the region of the game, then the original scan."""
    older = is_older(source)
    wanted = set() if older else regions(source_name(source))
    return bool(wanted) and game.code[3] not in wanted, older, not wanted


def ask(source, similar):
    """Returns the game that the user names, or None."""
    print(f'\n{source_name(source)}')
    for i, game in enumerate(similar, 1):
        print(f'  {i}: {game.stem}')
    try:
        answer = input('Which game is it? A number, or Enter for none: ').strip()
    except EOFError:        # NUL looks like a terminal on Windows
        return None
    return similar[int(answer) - 1] if answer.isdigit() and 0 < int(answer) <= len(similar) else None


def write_playlist(root, library, folder):
    """A list of the games with a manual, which the menu opens like any other playlist."""
    names = {name[:-len('.manual')].lower() for name in os.listdir(folder) if name.endswith('.manual') and not name.startswith('.')}
    codes = {match.group(1).upper()[:3] for match in (re.search(r'\((\w{4})\)$', name) for name in names) if match}
    best = {}
    for game in library.games:
        by_code = not game.homebrew() and not game.hack and game.code[:3] in codes
        if by_code or game.stem.lower() in names:
            key = game.code[:3] if by_code else game.stem       # One version of each game
            if key not in best or original_first(game) < original_first(best[key]):
                best[key] = game
    path = os.path.join(root, PLAYLIST)
    if os.path.exists(path):
        with open(path, encoding='utf-8', errors='replace') as f:
            if MADE_BY not in f.read().splitlines():
                return 'this playlist is yours, so it stays as it is'
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with replacing(path) as f:
        lines = ['#EXTM3U', MADE_BY] + [f'/{game.path}' for game in sorted(best.values(), key=lambda g: g.title.lower())]
        f.write(('\n'.join(lines) + '\n').encode())
    return f'{len(best)} games'


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('card', help='the SD card, or a folder with the same files')
    parser.add_argument('source', nargs='*', help='without one, only the playlist is written again')
    parser.add_argument('--game', help='the game this manual is for: a name, a file or a game code')
    parser.add_argument('--single', action='store_true', help='each scan is one page, even a wide one')
    parser.add_argument('--again', action='store_true', help='also make manuals that are already there')
    parser.add_argument('--list', action='store_true', help='only show which game each manual is for')
    arguments = parser.parse_args()
    sys.stdout.reconfigure(errors='replace')

    if not os.path.isdir(arguments.card):
        raise SystemExit(f'{arguments.card} is not there.')
    sources = list(find_sources(arguments.source))
    if arguments.source and not sources:
        raise SystemExit('There are no PDFs, CBZ files or folders of pictures in there.')
    magick = find_magick() if sources else None
    if any(source.lower().endswith('.pdf') for source in sources) and not shutil.which('pdftoppm'):
        raise SystemExit('pdftoppm is missing. Install Poppler, or save the pages of the PDFs as pictures in folders.')
    os.environ.setdefault('MAGICK_THREAD_LIMIT', '1')       # Several run at once
    library = Library(arguments.card)
    if not library.games:
        raise SystemExit(f'There are no games in {arguments.card}.')

    jobs, unsure = {}, []
    if arguments.game and sources:
        game = library.find_given(arguments.game)
        jobs[manual_name(game)] = sources, game
        sources = []
    for source in sources:
        if is_older(source):
            game, similar = library.find_code(older_code(source)), []
        else:
            game, similar = library.find(source_name(source))
        if not game and similar and not arguments.list and sys.stdin.isatty():
            game = ask(source, similar)
        if not game:
            unsure.append((source, similar, None))
            continue
        name = manual_name(game)
        if name in jobs:
            other = jobs[name][0][0]
            source, other = sorted((other, source), key=lambda s: rank(s, game))
            unsure.append((other, [game], source))
        jobs[name] = [source], game

    folder = os.path.join(arguments.card, 'menu', 'manuals')
    failed = 0
    if arguments.list:
        for own, game in jobs.values():
            print(f'{" + ".join(map(source_name, own))}  ->  {game.stem}')
    else:
        os.makedirs(folder, exist_ok=True)
        with concurrent.futures.ProcessPoolExecutor() as pool:
            for i, (name, (own, _)) in enumerate(jobs.items(), 1):
                path = os.path.join(folder, name)
                if os.path.exists(path) and not arguments.again:
                    print(f'{i}/{len(jobs)} {name}: already there')
                    continue
                try:
                    pages, size = make_manual(magick, pool, own, path, arguments.single)
                    print(f'{i}/{len(jobs)} {name}: {pages} pages, {size / 1e6:.0f} MB', flush=True)
                except Exception as error:      # Whatever is wrong with one, the others are still made
                    failed += 1
                    print(f'{i}/{len(jobs)} {name}: {error or type(error).__name__}', flush=True)
        print(f'{PLAYLIST}: {write_playlist(arguments.card, library, folder)}')

    if unsure:
        print(f'\nNo manual was made for {len(unsure)}. Name the game with --game to make one:')
        for source, similar, other in unsure:
            print(f'  {source_name(source)}')
            if other:
                print(f'      {similar[0].stem} already gets {source_name(other)}')
            elif similar:
                print(f'      maybe {" or ".join(g.stem for g in similar)}')
            else:
                print('      no game on the card has a similar name')
    if failed or unsure:
        sys.exit(1)


if __name__ == '__main__':
    main()

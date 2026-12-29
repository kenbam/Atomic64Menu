#!/usr/bin/env python3
"""Packs the downloads of a release: make_zip.py OUT --menu sc64menu.n64 --emulators FOLDER [--art FOLDER --labels FILE --manuals FOLDER]

FOLDER of the emulators is what tools/emulators/make_zip.py wrote. The one with the art has metadata/, boxes.pack,
boxes-large.pack and "picture sources.csv", and the one with the manuals only .manual files.

OUT/menu gets the files for the release of the menu, OUT/extras the ones for the project with the scans, and
OUT/box-art the files that setup_card.py downloads. box-art.json is updated for them. It stops while the speed table in
README.md is not filled in, because that is what everybody sees next to the files.
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import zipfile

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'library'))
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'covers'))
import games as game_data     # noqa: E402
from games_index import GamesIndex     # noqa: E402
from make_cover_pack import DITHER, read_png     # noqa: E402
from project import EXTRAS_PAGE, HOME_PAGE, NAME     # noqa: E402

REPOSITORY = os.path.normpath(os.path.join(game_data.HERE, '..', '..'))
VERSION = '1.4.0'
BOX_ART = 'box-art-1'           # The release in the other project for setup_card.py
ABOUT = 'menu/about'            # The menu does not show the folder "menu"
DATE = (2026, 1, 1, 0, 0, 0)    # The same files give the same zip
LARGEST = (1 << 31) - 1         # On GitHub
PACKS = ('boxes.pack', 'boxes-large.pack')
LABELS = 'labels-large.pack'    # For a menu that shows the label of a cartridge from close
SOURCES = 'picture sources.csv'

README = f"""{NAME} {VERSION}

NEW CARD: copy everything in here to the top of an SD card, and your games into any folders except "menu".
Put the card in the SummerCart64 and turn on the console.

UPDATE: copy sc64menu.n64, and games.idx into the folder "menu" on the card. Never copy the whole
folder "menu" over the one on your card. A Mac deletes the old folder, and with it your settings, playtime,
favorites and older saves.

The menu looks at your games while you use it. Then Discover and the search over the whole card know them.

Guide: {HOME_PAGE}/blob/main/docs/10_getting_started_sd.md
Box art and manuals: {EXTRAS_PAGE}
Licenses and where the pictures come from: {ABOUT}
NES:  https://github.com/kenbam/Atomic64NES, based on Neon64 2.0 by Adam Gashlin (hcs)
SNES: https://github.com/kenbam/n64-snes, from sodium64 by Hydr8gon and ironangelo
Sega: https://github.com/kenbam/smsPlus64, from smsPlus64 by Frank Hoedemakers
Genesis: https://github.com/kenbam/Atomic64Genesis
Game Boy: https://github.com/kenbam/Atomic64GameBoy
"""


def find_gaps(readme):
    """Returns the lines of the README that still wait for something. A row without any text is the head of a table of pictures."""
    return [line for line in readme.splitlines() if re.search(r'\b(VERSION|DATE)\b', line) or re.search(r'^\|.*[^|\s].*\|\s*\|', line)]


def read_text(path):
    """The line endings depend on the clone."""
    with open(path, 'rb') as f:
        return f.read().replace(b'\r\n', b'\n')


def tracked(*paths):
    """Only what is in Git, so nothing private gets in by accident."""
    output = subprocess.run(['git', '-C', REPOSITORY, 'ls-files', '-z', '--', *paths], capture_output=True, check=True).stdout
    return [path for path in output.decode().split('\0') if path]


def menu_files(menu, emulators):
    """Returns {path on the card: content or path of the file}."""
    known = game_data.Games()
    if not known.by_code:
        sys.exit('tools/setup/games.json is missing.')
    files = {'README.txt': README.encode(), 'sc64menu.n64': menu, 'menu/texts.pack': game_data.pack(known),
             'menu/games.idx': GamesIndex(known).data,
             f'{ABOUT}/LICENSE.md': read_text(os.path.join(REPOSITORY, 'LICENSE.md')),
             f'{ABOUT}/licenses of other projects.txt': read_text(os.path.join(REPOSITORY, 'docs', 'licenses.txt'))}
    with zipfile.ZipFile(os.path.join(emulators, 'emulators.zip')) as package:
        files.update({name: package.read(name) for name in package.namelist()})
    for path in tracked('playlists/examples'):
        files[f'Playlists/{os.path.basename(path)}'] = read_text(os.path.join(REPOSITORY, path))
    return files


def art_files(folder):
    """Returns {path in the folder "menu" of the card: path of the file}. Stops at anything that is not a picture."""
    files = {name: os.path.join(folder, name) for name in PACKS}
    for parent, _, names in os.walk(os.path.join(folder, 'metadata')):
        for name in names:
            path = os.path.join(parent, name)
            if not re.fullmatch(r'(boxart|gamepak)_(front|back|top|bottom|left|right)\.png', name):
                sys.exit(f'{path} is not a picture for the menu.')
            files[os.path.relpath(path, folder).replace(os.sep, '/')] = path
    return files


def native(path):
    """The picture as the menu keeps it. It shows twice as fast as a PNG, and the menu doesn't have to write its own copy."""
    rows = read_png(path)
    pixels = bytearray()
    for y, row in enumerate(rows):
        for x, pixel in enumerate(row):
            r, g, b = (min(31, int(v * 31 / 255 + (DITHER[y & 3][x & 3] + .5) / 16)) for v in pixel[:3])
            pixels += struct.pack('>H', r << 11 | g << 6 | b << 1 | 1)
    return struct.pack('>4I', 0x4E494D47, len(rows[0]), len(rows), len(pixels)) + pixels       # See native_image.c


def manual_files(folder):
    names = sorted(os.listdir(folder))
    for name in names:
        if not name.endswith('.manual'):
            sys.exit(f'{name} is not a manual.')
    return {f'manuals/{name}': os.path.join(folder, name) for name in names}


def write_zip(path, files):
    """Pictures, packs and manuals are stored as they are. They don't get smaller, and unpacking is faster."""
    with zipfile.ZipFile(path, 'w') as target:
        for name, content in sorted(files.items()):
            entry = zipfile.ZipInfo(name, DATE)
            entry.create_system, entry.external_attr = 3, 0o100644 << 16
            stored = name.endswith(('.png', '.manual', '-large.pack', 'boxes.pack'))
            entry.compress_type = zipfile.ZIP_STORED if stored else zipfile.ZIP_DEFLATED
            if not isinstance(content, str):
                target.writestr(entry, content, compresslevel=9)
                continue
            entry.file_size = os.path.getsize(content)
            with open(content, 'rb') as source, target.open(entry, 'w') as copy:
                shutil.copyfileobj(source, copy, 1 << 20)
    size = os.path.getsize(path)
    if size > LARGEST:
        sys.exit(f'{path} is too large for GitHub.')
    print(f'{len(files)} files, {size / 1e6:.1f} MB: {path}')


def sha256(path):
    digest = hashlib.sha256()
    with open(path, 'rb') as f:
        while part := f.read(1 << 20):
            digest.update(part)
    return digest.hexdigest()


def write_sums(folder):
    names = sorted(name for name in os.listdir(folder) if name.endswith(('.zip', '.n64', '.pack', '.idx')))
    with open(os.path.join(folder, 'SHA256SUMS.txt'), 'w', encoding='utf-8', newline='\n') as f:
        f.writelines(f'{sha256(os.path.join(folder, name))}  {name}\n' for name in names)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('out')
    parser.add_argument('--menu', required=True)
    parser.add_argument('--emulators', required=True)
    parser.add_argument('--art')
    parser.add_argument('--labels')
    parser.add_argument('--manuals')
    options = parser.parse_args()
    gaps = find_gaps(read_text(os.path.join(REPOSITORY, 'README.md')).decode())
    if gaps:
        sys.exit('README.md is not finished:\n' + '\n'.join(gaps))

    def folder(name):
        path = os.path.join(options.out, name)
        os.makedirs(path, exist_ok=True)
        return path

    menu = folder('menu')
    files = menu_files(options.menu, options.emulators)
    write_zip(os.path.join(menu, 'n64-menu.zip'), files)
    shutil.copyfile(options.menu, os.path.join(menu, 'sc64menu.n64'))
    with open(os.path.join(menu, 'games.idx'), 'wb') as f:         # For updates
        f.write(files['menu/games.idx'])
    for name in ('emulators.zip', 'emulators-source.zip'):
        shutil.copyfile(os.path.join(options.emulators, name), os.path.join(menu, name))
    write_sums(menu)

    if options.art:
        extras, for_tool = folder('extras'), folder('box-art')
        art, sources = art_files(options.art), read_text(os.path.join(options.art, SOURCES))
        pictures = {name: path for name, path in art.items() if name not in PACKS}
        if options.labels:
            art[LABELS] = options.labels
        art = {**{f'{name}.nimg': native(path) for name, path in pictures.items()}, **{name: path for name, path in art.items() if name not in pictures}}
        write_zip(os.path.join(extras, 'n64-menu-complete.zip'),
                  {**files, **{f'menu/{name}': path for name, path in art.items()}, f'{ABOUT}/{SOURCES}': sources})
        write_zip(os.path.join(extras, 'n64-menu-art.zip'), {**art, SOURCES: sources})
        write_zip(os.path.join(for_tool, 'n64-box-art.zip'), {**pictures, SOURCES: sources})
        packs = [name for name in (*PACKS, LABELS) if name in art]
        for name in packs:
            shutil.copyfile(art[name], os.path.join(for_tool, name))
        write_sums(for_tool)
        downloads = {name: [os.path.getsize(os.path.join(for_tool, name)), sha256(os.path.join(for_tool, name))] for name in ('n64-box-art.zip', *packs)}
        with open(os.path.join(game_data.HERE, 'box-art.json'), 'w', encoding='utf-8', newline='\n') as f:
            lines = ',\n'.join(f'  {json.dumps(name)}: {json.dumps(value)}' for name, value in downloads.items())
            f.write(f'{{\n "release": "{BOX_ART}",\n "files": {{\n{lines}\n }}\n}}\n')
    if options.manuals:
        write_zip(os.path.join(folder('extras'), 'n64-menu-manuals.zip'), manual_files(options.manuals))
    if options.art or options.manuals:
        write_sums(folder('extras'))


if __name__ == '__main__':
    main()

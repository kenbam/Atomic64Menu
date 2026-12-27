#!/usr/bin/env python3
"""Packs what a new user needs into one file: make_zip.py [OUT.zip]

Build the menu first, and games.json with make_games_file.py. The folder "Without Python" in it is for people who only
want to copy files. No pictures, games or cheats are packed. It stops while the speed table in README.md is not filled in,
because that is what everybody sees next to the file.
"""
import os
import re
import subprocess
import sys
import zipfile

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'library'))
import games as game_data     # noqa: E402
from project import HOME_PAGE     # noqa: E402

REPOSITORY = os.path.join(game_data.HERE, '..', '..')
TOP = 'N64 menu'
PLAIN = f'{TOP}/Without Python'
DATE = (2026, 1, 1, 0, 0, 0)    # The same files give the same zip

START = f"""1. Copy your N64 games to the SD card, in any folders.
2. With the card in the PC, open a terminal in this folder and run

     python setup_card.py D:

   Use the letter of your card. On macOS and Linux it is

     python3 setup_card.py /Volumes/N64

3. Put the card in the SummerCart64 and turn the console on.

No Python? Copy everything in the folder "Without Python" to the card. You get the menu, the descriptions and the playlists
that fill themselves, but no box art and no Discover.

The guide: {HOME_PAGE}/blob/main/docs/10_getting_started_sd.md
The menu, the tool and the descriptions are under the license in LICENSE.md. The other file about licenses has those of the
projects that are in the menu.
"""


def find_gaps(readme):
    """Returns the lines of the README that still wait for something."""
    return [line for line in readme.splitlines() if re.search(r'\b(VERSION|DATE)\b', line) or re.search(r'^\|.*\|\s*\|', line)]


def tracked(*paths):
    """Only what is in Git, so nothing private gets in by accident."""
    output = subprocess.run(['git', '-C', REPOSITORY, 'ls-files', '-z', '--', *paths], capture_output=True, check=True).stdout
    return [path for path in output.decode().split('\0') if path]


def find_files():
    """Returns {path in the zip: content or path of the file}."""
    files = {f'{TOP}/START HERE.txt': START.encode(), f'{TOP}/LICENSE.md': os.path.join(REPOSITORY, 'LICENSE.md'),
             f'{TOP}/licenses of other projects.txt': os.path.join(REPOSITORY, 'docs', 'licenses.txt')}
    for path in tracked('tools/setup_card.py', 'tools/setup', 'tools/covers', 'tools/library', 'tools/cheats', 'tools/manuals'):
        if os.path.basename(path) not in ('make_zip.py', 'make_games_file.py', 'check_in_game.py', 'check_handler.py'):
            files[f'{TOP}/{path.split("/", 1)[1]}'] = os.path.join(REPOSITORY, path)
    for path in tracked('playlists/examples'):
        name = os.path.basename(path)
        files[f'{TOP}/playlists/{name}'] = os.path.join(REPOSITORY, path)
        with open(os.path.join(REPOSITORY, path), encoding='utf-8') as f:
            if '#SC64_GAME=' not in f.read():       # Those need the list of games
                files[f'{PLAIN}/Playlists/{name}'] = os.path.join(REPOSITORY, path)

    menu = os.path.join(REPOSITORY, 'output', 'sc64menu.n64')
    files[f'{TOP}/sc64menu.n64'] = files[f'{PLAIN}/sc64menu.n64'] = menu
    known = game_data.Games()
    if not os.path.exists(menu) or not known.by_code:
        sys.exit('output/sc64menu.n64 or tools/setup/games.json is missing.')
    files[f'{TOP}/setup/games.json'] = os.path.join(game_data.HERE, 'games.json')
    files[f'{PLAIN}/menu/texts.pack'] = game_data.pack(known)
    return files


def main():
    path = sys.argv[1] if len(sys.argv) > 1 else os.path.normpath(os.path.join(REPOSITORY, 'output', 'n64-menu.zip'))
    with open(os.path.join(REPOSITORY, 'README.md'), encoding='utf-8') as f:
        gaps = find_gaps(f.read())
    if gaps:
        sys.exit('README.md is not finished:\n' + '\n'.join(gaps))
    files = find_files()
    with zipfile.ZipFile(path, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as target:
        for name, content in sorted(files.items()):
            if isinstance(content, str):
                with open(content, 'rb') as f:
                    content = f.read()
                if b'\0' not in content:       # The line endings depend on the clone
                    content = content.replace(b'\r\n', b'\n')
            entry = zipfile.ZipInfo(name, DATE)
            entry.compress_type, entry.external_attr = zipfile.ZIP_DEFLATED, 0o100644 << 16
            target.writestr(entry, content)
    print(f'{len(files)} files, {os.path.getsize(path) / 1e6:.1f} MB: {path}')


if __name__ == '__main__':
    main()

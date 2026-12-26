"""Manuals from PDFs of the user, or from a public set at archive.org. manuals.json has the size and SHA-256 of each file in it."""
import hashlib
import json
import os
import shutil
import subprocess
import sys
import urllib.parse
import urllib.request

import make_manuals

HERE = os.path.dirname(os.path.abspath(__file__))
SET = 'Nintendo64Manuals_201812'
SIZE_ON_CARD = 15_000_000       # Of one manual, a bit more than most need


class ManualsError(Exception):
    """What to tell the user."""


def check_tools():
    """The scans are converted on this computer, with two programs that many people don't have."""
    missing = [name for name, found in (('ImageMagick', has_magick()), ('Poppler', shutil.which('pdftoppm'))) if not found]
    if missing:
        packages = {'win32': 'winget install ImageMagick.ImageMagick oschwartz10612.Poppler', 'darwin': 'brew install imagemagick poppler'}
        raise ManualsError(f'No manuals were made. They need programs that are missing on this computer: {", ".join(missing)}. To get them, run\n\n  '
                           + packages.get(sys.platform, 'sudo apt install imagemagick poppler-utils')
                           + '\n\nThen open a new terminal and start this again.')


def has_magick():
    try:
        return make_manuals.find_magick()
    except SystemExit:
        return None


def choose(root):
    """Returns the names in the public set for the games on the card that have no manual yet, the best one for each."""
    with open(os.path.join(HERE, 'manuals.json'), encoding='utf-8') as f:
        known = json.load(f)
    library = make_manuals.Library(root)
    best = {}
    for name in known:
        game, _ = library.find(name)
        if game:
            file = make_manuals.manual_name(game)
            order = make_manuals.rank(name + '.pdf', game)
            if not os.path.exists(os.path.join(root, 'menu', 'manuals', file)) and (file not in best or order < best[file][0]):
                best[file] = order, name
    return {name: known[name] for _, name in best.values()}


def is_right(path, size, sha256):
    if not os.path.isfile(path) or os.path.getsize(path) != size:
        return False
    with open(path, 'rb') as f:
        return hashlib.sha256(f.read()).hexdigest() == sha256


def download(names, folder, progress):
    """Returns the paths of the PDFs. The ones that are there already are not downloaded again."""
    os.makedirs(folder, exist_ok=True)
    paths, done, total = [], 0, sum(size for size, _ in names.values())
    for name, (size, sha256) in names.items():
        path = os.path.join(folder, name + '.pdf')
        if not is_right(path, size, sha256):
            url = f'https://archive.org/download/{SET}/{urllib.parse.quote(name)}.pdf'
            try:
                with urllib.request.urlopen(url, timeout=60) as source, open(path + '.part', 'wb') as target:
                    left = size + 1
                    while part := source.read(min(left, 1 << 18)):
                        left -= len(part)
                        target.write(part)
                        progress(done + size + 1 - left, total)
            except OSError as error:
                raise ManualsError(f'The manuals could not be downloaded ({error}). Start again to go on from here.') from error
            if not is_right(path + '.part', size, sha256):
                os.remove(path + '.part')
                raise ManualsError(f'The download of "{name}" is not the expected file. It was not used.')
            os.replace(path + '.part', path)
        done += size
        progress(done, total)
        paths.append(path)
    return paths


def make(root, sources):
    """Converts them. make_manuals.py shows what it does."""
    sys.stdout.flush()
    subprocess.run([sys.executable, make_manuals.__file__, root, *sources], check=False)

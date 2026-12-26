"""Manuals from PDFs of the user, or from a public set at archive.org. manuals.json has the size and SHA-256 of each file in it."""
import json
import os
import shutil
import subprocess
import sys
import urllib.parse

import make_manuals
from download import DownloadError, fetch

HERE = os.path.dirname(os.path.abspath(__file__))
SET = 'Nintendo64Manuals_201812'
SIZE_ON_CARD = 15_000_000       # Of one manual, a bit more than most need


def check_tools():
    """The scans are converted on this computer, with two programs that many people don't have."""
    missing = [name for name, found in (('ImageMagick', has_magick()), ('Poppler', shutil.which('pdftoppm'))) if not found]
    if missing:
        packages = {'win32': 'winget install ImageMagick.ImageMagick oschwartz10612.Poppler', 'darwin': 'brew install imagemagick poppler'}
        raise DownloadError(f'No manuals were made. They need programs that are missing on this computer: {", ".join(missing)}. To get them, run\n\n  '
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


def download(names, folder, progress):
    """Returns the paths of the PDFs. The ones that are there already are not downloaded again."""
    paths, done, total = [], 0, sum(size for size, _ in names.values())
    for name, (size, sha256) in names.items():
        paths.append(os.path.join(folder, name + '.pdf'))
        fetch(f'https://archive.org/download/{SET}/{urllib.parse.quote(name)}.pdf', paths[-1], size, sha256,
              lambda part, done=done: progress(done + part, total))
        done += size
    return paths


def make(root, sources):
    """Converts them. make_manuals.py shows what it does."""
    sys.stdout.flush()
    subprocess.run([sys.executable, make_manuals.__file__, root, *sources], check=False)

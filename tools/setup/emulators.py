"""The emulators from the release of the menu. emulators.json has the SHA-256 of the download, and of each file in it the ones of all our versions, newest first."""
import hashlib
import json
import os
import zipfile

from download import DownloadError, fetch, is_right
from project import HOME_PAGE

FOLDER = 'menu/emulators'
ZIP, CREDITS = 'emulators.zip', 'credits.txt'
HERE = os.path.dirname(os.path.abspath(__file__))
with open(os.path.join(HERE, 'emulators.json'), encoding='utf-8') as source:
    DOWNLOAD = json.load(source)


def size():
    return DOWNLOAD['files'][ZIP][0]


def state(card, name):
    """What is on the card: 'missing', 'newest', 'older' is another version of ours, 'own' is from the user. Raises CardError."""
    data = card.read(f'{FOLDER}/{name}')
    if data is None:
        return 'missing'
    digest = hashlib.sha256(data).hexdigest()
    versions = DOWNLOAD['credits'] if name == CREDITS else DOWNLOAD['versions'][name]
    return 'newest' if digest == versions[0] else 'older' if digest in versions else 'own'


def is_downloaded():
    return is_right(os.path.join(HERE, 'download', ZIP), *DOWNLOAD['files'][ZIP])


def download(progress):
    """Returns {name: content}. Raises DownloadError."""
    path = os.path.join(HERE, 'download', ZIP)
    fetch(f'{HOME_PAGE}/releases/download/{DOWNLOAD["release"]}/{ZIP}', path, *DOWNLOAD['files'][ZIP], lambda done: progress(min(done, size()), size()))
    with zipfile.ZipFile(path) as package:
        files = {name: package.read(f'{FOLDER}/{name}') for name in (*DOWNLOAD['versions'], CREDITS)}
    for name, versions in DOWNLOAD['versions'].items():
        if hashlib.sha256(files[name]).hexdigest() != versions[0]:
            raise DownloadError(f'{ZIP} and the list of emulators do not fit together.')
    return files

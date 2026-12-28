"""Box art from a folder or a zip of the user, or from the project with the scans. box-art.json has the size and SHA-256 of its files."""
import json
import os
import re
import struct
import zipfile
import zlib

from download import fetch, is_right
from games import MORE_REGIONS
from make_cover_pack import DAMAGED, read_png, resize
from project import EXTRAS_PAGE

NAMES = ('boxart_front', 'boxart_back', 'boxart_top', 'boxart_bottom', 'boxart_left', 'boxart_right', 'gamepak_front', 'gamepak_back')
EUROPE = 'DFISXYZU'       # And Australia. They mostly have the European box.
MAX_SIDE = 158              # Larger ones are not shown, see boxart.c
MAX_BYTES = 256 * 1024
MAX_SOURCE_BYTES = 32 * 1024 * 1024

HERE = os.path.dirname(os.path.abspath(__file__))
with open(os.path.join(HERE, 'box-art.json'), encoding='utf-8') as source:
    DOWNLOADS = json.load(source)
PICTURES, BOXES, LARGE_BOXES, LABELS = 'n64-box-art.zip', 'boxes.pack', 'boxes-large.pack', 'labels-large.pack'


class PicturesError(Exception):
    """What to tell the user."""


def size_of(data):
    """Width and height of a PNG, or None."""
    if len(data) < 33 or data[:8] != b'\x89PNG\r\n\x1a\n' or data[12:16] != b'IHDR':
        return None
    return struct.unpack_from('>II', data, 16)


def write_png(rows):
    raw = b''.join(b'\0' + bytes(min(255, round(v)) for pixel in row for v in pixel) for row in rows)

    def chunk(kind, body):
        return struct.pack('>I', len(body)) + kind + body + struct.pack('>I', zlib.crc32(kind + body))
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', len(rows[0]), len(rows), 8, 2, 0, 0, 0))
            + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))


def shrink(path):
    """Returns the PNG at this path, not larger than the menu shows. Raises ValueError if it can't be read."""
    try:
        with open(path, 'rb') as f:
            data = f.read(MAX_SOURCE_BYTES + 1)
    except OSError as error:
        raise ValueError(error.strerror) from error
    if len(data) > MAX_SOURCE_BYTES:
        raise ValueError('too large')
    size = size_of(data)
    if not size or not all(size):
        raise ValueError('not a PNG')
    if max(size) <= MAX_SIDE and len(data) <= MAX_BYTES:
        return data
    try:
        rows = read_png(path)
        width, height = len(rows[0]), len(rows)
        box = (158, 112) if width > height * 1.25 else (112, 158) if height > width * 1.25 else (129, 112)
        scale = min(box[0] / width, box[1] / height)
        return write_png(resize(rows, max(1, round(width * scale)), max(1, round(height * scale))))
    except DAMAGED as error:
        raise ValueError(str(error) if isinstance(error, ValueError) else 'damaged') from error


class Pictures:
    def find(self, folder):
        """folder is a path in menu/metadata. Returns {name: function that returns the picture}"""
        raise NotImplementedError

    def find_game(self, code, like=None):
        """From another region if there is no front for this one. `like` is the same game with another code."""
        regions = 'P' * (code[3] in EUROPE) + MORE_REGIONS
        for other in filter(None, (code, like, *(code[:3] + region for region in regions))):
            found = self.find('/'.join(other))
            if 'boxart_front' in found:
                return found
        return {}

    def find_name(self, stem):
        return {}


class ZipPictures(Pictures):
    """It is only read, never unpacked."""

    def __init__(self, path):
        try:
            self.zip = zipfile.ZipFile(path)
        except zipfile.BadZipFile as error:
            raise PicturesError(f'{path} is not a zip file, or damaged.') from error
        self.entries = {entry.filename: entry for entry in self.zip.infolist()}

    def find(self, folder):
        paths = {name: f'metadata/{folder}/{name}.png' for name in NAMES}
        return {name: lambda path=path: self.read(self.entries[path]) for name, path in paths.items() if path in self.entries}

    def read(self, entry):
        size = None
        if entry.file_size <= MAX_BYTES:
            try:
                data = self.zip.read(entry)
            except (zipfile.BadZipFile, RuntimeError, EOFError, *DAMAGED) as error:      # RuntimeError: has a password, or is packed in another way
                raise ValueError('damaged, or packed in a way that this tool can\'t read') from error
            size = size_of(data)
        if not size or not 0 < min(size) <= max(size) <= MAX_SIDE:
            raise ValueError('not a picture for the menu')
        return data


class FolderPictures(Pictures):
    """Named like on a card (N/G/E/E/boxart_front.png), or like the ROMs (GoldenEye 007 (USA).png)."""

    def __init__(self, path):
        self.roots = [os.path.join(path, *parts) for parts in ((), ('metadata',), ('menu', 'metadata'))]
        self.by_name = {}
        for folder, _, names in os.walk(path):
            for name in names:
                if name.lower().endswith('.png') and not name.startswith('.') and name[:-4] not in NAMES:
                    self.by_name.setdefault(plain(name[:-4]), os.path.join(folder, name))

    def find(self, folder):
        for root in self.roots:
            paths = {name: os.path.join(root, *folder.split('/'), name + '.png') for name in NAMES}
            found = {name: lambda path=path: shrink(path) for name, path in paths.items() if os.path.exists(path)}
            if found:
                return found
        return {}

    def find_name(self, stem):
        path = self.by_name.get(plain(stem))
        return {'boxart_front': lambda: shrink(path)} if path else {}


def plain(name):
    """Collections write _ for characters that a file name can't have."""
    return re.sub(r'[&*/:`<>?\\|"_]', '_', name).lower()


def size_of_download(name):
    return DOWNLOADS['files'][name][0]


def is_downloaded(name):
    return is_right(os.path.join(HERE, 'download', name), *DOWNLOADS['files'][name])


def download(name, progress):
    """Returns the path of the file. Downloads it the first time."""
    size, sha256 = DOWNLOADS['files'][name]
    path = os.path.join(HERE, 'download', name)
    fetch(f'{EXTRAS_PAGE}/releases/download/{DOWNLOADS["release"]}/{name}', path, size, sha256, lambda done: progress(min(done, size), size))
    return path


def open_folder_or_zip(path):
    if os.path.isdir(path):
        return FolderPictures(path)
    if os.path.isfile(path):
        return ZipPictures(path)
    raise PicturesError(f'There is no folder or zip file {path}.')

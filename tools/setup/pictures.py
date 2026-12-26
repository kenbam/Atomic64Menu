"""Box art from a folder of the user, or from the public n64-flashcart-menu-metadata project."""
import hashlib
import os
import re
import struct
import urllib.request
import zipfile
import zlib

from make_cover_pack import read_png, resize

NAMES = ('boxart_front', 'boxart_back', 'boxart_top', 'boxart_bottom', 'boxart_left', 'boxart_right', 'gamepak_front', 'gamepak_back')
REGIONS = 'EPJUA'
MAX_SIDE = 158              # Larger ones are not shown, see boxart.c
MAX_BYTES = 256 * 1024
MAX_SOURCE_BYTES = 32 * 1024 * 1024

URL = 'https://github.com/n64-tools/n64-flashcart-menu-metadata/releases/download/v0.1.0/release-metadata.zip'
SIZE = 54252321
SHA256 = '7387c3dc2300955a4ab0de68f7c3271071cf6e728921fe7f952ab32fcd291b5d'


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
    if os.path.getsize(path) > MAX_SOURCE_BYTES:
        raise ValueError('too large')
    with open(path, 'rb') as f:
        data = f.read()
    size = size_of(data)
    if not size or not all(size):
        raise ValueError('not a PNG')
    width, height = size
    if max(size) <= MAX_SIDE and len(data) <= MAX_BYTES:
        return data
    try:
        rows = read_png(path)
    except (KeyError, IndexError, struct.error, zlib.error) as error:
        raise ValueError('damaged') from error
    width, height = len(rows[0]), len(rows)
    box = (158, 112) if width > height * 1.25 else (112, 158) if height > width * 1.25 else (129, 112)
    scale = min(box[0] / width, box[1] / height)
    return write_png(resize(rows, max(1, round(width * scale)), max(1, round(height * scale))))


class ZipPictures:
    """The downloaded file. It is only read, never unpacked."""

    def __init__(self, path):
        self.zip = zipfile.ZipFile(path)
        self.entries = {entry.filename: entry for entry in self.zip.infolist()}

    def find(self, code, stem):
        """Returns {name: function that returns the picture}, from another region if there is none for this one."""
        for region in dict.fromkeys(code[3] + REGIONS):
            folder = 'metadata/' + '/'.join(code[:3] + region)
            found = {name: self.entries[f'{folder}/{name}.png'] for name in NAMES if f'{folder}/{name}.png' in self.entries}
            if 'boxart_front' in found:
                return {name: lambda entry=entry: self.read(entry) for name, entry in found.items()}
        return {}

    def read(self, entry):
        size = None
        if entry.file_size <= MAX_BYTES:
            data = self.zip.read(entry)
            size = size_of(data)
        if not size or not 0 < min(size) <= max(size) <= MAX_SIDE:
            raise ValueError('not a picture for the menu')
        return data


class FolderPictures:
    """Named like on a card (N/G/E/E/boxart_front.png), or like the ROMs (GoldenEye 007 (USA).png)."""

    def __init__(self, path):
        self.roots = [os.path.join(path, *parts) for parts in ((), ('metadata',), ('menu', 'metadata'))]
        self.by_name = {}
        for folder, _, names in os.walk(path):
            for name in names:
                if name.lower().endswith('.png') and not name.startswith('.') and name[:-4] not in NAMES:
                    self.by_name.setdefault(plain(name[:-4]), os.path.join(folder, name))

    def find(self, code, stem):
        for region in dict.fromkeys(code[3] + REGIONS) if code.isalnum() else ():
            for root in self.roots:
                folder = os.path.join(root, *code[:3], region)
                found = {name: os.path.join(folder, name + '.png') for name in NAMES if os.path.exists(os.path.join(folder, name + '.png'))}
                if 'boxart_front' in found:
                    return {name: lambda path=path: shrink(path) for name, path in found.items()}
        path = self.by_name.get(plain(stem))
        return {'boxart_front': lambda: shrink(path)} if path else {}


def plain(name):
    """Collections write _ for characters that a file name can't have."""
    return re.sub(r'[&*/:`<>?\\|"_]', '_', name).lower()


def check_download(path):
    digest = hashlib.sha256()
    with open(path, 'rb') as f:
        while part := f.read(1 << 20):
            digest.update(part)
    return digest.hexdigest() == SHA256


def download(folder, progress):
    """Returns the path of the file. Downloads it the first time."""
    path = os.path.join(folder, 'release-metadata.zip')
    if os.path.exists(path):
        if check_download(path):
            return path
        raise PicturesError(f'{path} is not the expected file. Delete it and start again.')
    os.makedirs(folder, exist_ok=True)
    try:
        with urllib.request.urlopen(URL, timeout=30) as source, open(path + '.part', 'wb') as target:
            done = 0
            while part := source.read(1 << 18):
                done += len(part)
                if done > SIZE:
                    break
                target.write(part)
                progress(done, SIZE)
    except OSError as error:
        raise PicturesError(f'The pictures could not be downloaded ({error}).\nDownload this file with your browser, put it in {folder}, '
                            f'and start again:\n{URL}') from error
    if not check_download(path + '.part'):
        os.remove(path + '.part')
        raise PicturesError('The download was not complete, or is not the expected file. Nothing of it was used. Please try again.')
    os.replace(path + '.part', path)
    return path


def open_folder_or_zip(path):
    if os.path.isdir(path):
        return FolderPictures(path)
    if os.path.isfile(path) and check_download(path):
        return ZipPictures(path)
    raise PicturesError(f'{path} is neither a folder nor the file release-metadata.zip of version 0.1.0.')

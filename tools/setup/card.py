"""The SD card: what kind it is, and writing files to it without losing the user's own."""
import ctypes
import json
import os
import re
import shutil
import subprocess
import sys
import zlib

from save_file import save_file

STATE_FILE = 'menu/setup.json'
# Nothing else on the card is ever written.
ALLOWED = re.compile(r'sc64menu\.n64|menu/(setup\.json|library\.idx|games\.idx|texts\.pack|covers\.pack|boxes(-large)?\.pack|labels-large\.pack|sc64menu-before(-\d+)?\.n64|library-before\.idx|covers-before\.pack)|menu/emulators/(neon64bu\.rom|sodium64\.z64|smsPlus64\.z64|atomic64genesis\.z64|Press-F\.z64|credits\.txt)|menu/metadata/.+|Playlists/.+\.m3u|(?!menu/).+\.datel\.txt')
FILE_SYSTEMS = ('fat', 'fat32', 'vfat', 'msdos', 'exfat', 'fuseblk')    # fuseblk can be exFAT on Linux
# Not possible on the card, or it leads out of the folder on Windows
BAD_NAME = re.compile(r'|.*[\\:*?"<>|\0-\x1f].*|.*[. ]|(con|prn|aux|nul|com\d|lpt\d)(\..*)?', re.I | re.S)
RESERVE = 32 * 1024 * 1024      # Left free for saves and the menu's own files


class CardError(Exception):
    """What to tell the user."""


class SetupCard:
    def __init__(self, root, dry_run=False):
        self.root, self.dry_run = root, dry_run
        self.count = {'new': 0, 'updated': 0, 'same': 0, 'kept': 0}
        self.kept = []
        self.bytes = 0
        self.state = {}
        try:
            with open(self.path(STATE_FILE), encoding='utf-8') as f:
                self.state = json.load(f)
        except (OSError, ValueError):
            pass
        if not isinstance(self.state, dict):
            self.state = {}
        self.files = self.state.setdefault('files', {})

    def path(self, relative):
        return os.path.join(self.root, *relative.split('/'))

    @staticmethod
    def check_name(relative):
        """The title of a homebrew game can have any characters. Raises ValueError."""
        if not ALLOWED.fullmatch(relative) or any(BAD_NAME.fullmatch(part) for part in relative.split('/')):
            raise ValueError('not a name for a file on the card')

    def write(self, relative, data, generated=False):
        """Writes a file, unless the user changed it. A generated file is always replaced. Returns what happened."""
        self.check_name(relative)
        path, checksum = self.path(relative), zlib.crc32(data)
        known, result = self.files.get(relative), 'new'
        if os.path.exists(path):
            result = 'updated'
            try:
                there = self.read_checksum(path)
            except OSError:
                there = 'unreadable'
            if there == checksum:
                result = 'same'
            elif not generated and there != known:
                result = 'kept'
                self.kept.append(relative)
        if result in ('new', 'updated'):
            self.put(relative, data)
        if result != 'kept':
            self.files[relative] = checksum
        self.count[result] += 1
        return result

    def read(self, relative):
        """Returns None if there is no such file. One that can't be read is not the same, so that nobody replaces it."""
        try:
            with open(self.path(relative), 'rb') as f:
                return f.read()
        except FileNotFoundError:
            return None
        except OSError as error:
            raise CardError(f'{relative} is on the card and can\'t be read ({error.strerror}). It was not changed.\n'
                            'Check the card for errors. If the file stays like this, delete it and run this again.') from error

    def is_ours(self, relative, data):
        """This tool wrote exactly that."""
        return zlib.crc32(data) == self.files.get(relative)

    def was_deleted(self, relative):
        """The user deleted a file of ours."""
        return relative in self.files and not os.path.exists(self.path(relative))

    def put(self, relative, data):
        self.check_name(relative)
        self.bytes += len(data)
        if self.dry_run:
            return
        path = self.path(relative)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        save_file(path, data)

    def save_state(self):
        self.put(STATE_FILE, json.dumps(self.state, separators=(',', ':'), sort_keys=True).encode())

    @staticmethod
    def read_checksum(path):
        with open(path, 'rb') as f:
            return zlib.crc32(f.read())

    def needed(self, sizes):
        """Bytes that files of these sizes take on the card."""
        cluster = cluster_size(self.root)
        return sum(-(-size // cluster) * cluster for size in sizes)

    def free(self):
        return max(0, shutil.disk_usage(self.root).free - RESERVE)


def cluster_size(root):
    if os.name == 'nt':
        sectors, sector = ctypes.c_ulong(), ctypes.c_ulong()
        drive = os.path.splitdrive(os.path.abspath(root))[0] + '\\'
        if ctypes.windll.kernel32.GetDiskFreeSpaceW(drive, ctypes.byref(sectors), ctypes.byref(sector), None, None):
            return sectors.value * sector.value or 32768
        return 32768
    return os.statvfs(root).f_frsize or 32768


def file_system(root):
    """Name in lower case, or '' if it is not known."""
    root = os.path.abspath(root)
    if os.name == 'nt':
        name = ctypes.create_unicode_buffer(64)
        drive = os.path.splitdrive(root)[0] + '\\'
        return name.value.lower() if ctypes.windll.kernel32.GetVolumeInformationW(drive, None, 0, None, None, None, name, 64) else ''
    mounts = []
    if os.path.exists('/proc/mounts'):
        with open('/proc/mounts', encoding='utf-8', errors='replace') as f:
            for line in f:
                _, place, kind = line.split()[:3]
                mounts.append((re.sub(r'\\(\d{3})', lambda m: chr(int(m[1], 8)), place), kind))
    else:
        output = subprocess.run(['mount'], capture_output=True, text=True, check=False).stdout
        mounts = re.findall(r' on (.+) \((\w+)', output)
    inside = [(len(place), kind) for place, kind in mounts if (root + '/').startswith(place.rstrip('/') + '/')]
    return max(inside)[1].lower() if inside else ''


def disk_of(path):
    return os.path.splitdrive(os.path.abspath(path))[0].lower() if os.name == 'nt' else os.stat(path).st_dev


def find_cards():
    """Folders of the drives that can be taken out."""
    if os.name == 'nt':
        drives = ctypes.windll.kernel32.GetLogicalDrives()
        removable = [f'{chr(65 + i)}:\\' for i in range(26) if drives >> i & 1 and ctypes.windll.kernel32.GetDriveTypeW(f'{chr(65 + i)}:\\') == 2]
        return [drive for drive in removable if os.path.isdir(drive)]
    places = ['/Volumes'] if sys.platform == 'darwin' else [f'/media/{os.environ.get("USER", "")}', f'/run/media/{os.environ.get("USER", "")}']
    found = [os.path.join(place, name) for place in places if os.path.isdir(place) for name in sorted(os.listdir(place))]
    return [path for path in found if os.path.ismount(path) and file_system(path) in FILE_SYSTEMS]


def check(root, any_folder=False):
    """Raises CardError if this can't be the SD card."""
    if not os.path.isdir(root):
        raise CardError(f'There is no folder {root}. Is the card in the reader?')
    if any_folder:
        return
    if not os.path.ismount(root):
        raise CardError(f'{root} is a folder and not the card itself. Give the drive, such as D: or /Volumes/N64.\n'
                        'To make a folder that you copy to a card later, add --folder.')
    own = os.path.expanduser('~'), os.environ.get('SystemRoot', os.sep)
    if disk_of(root) in [disk_of(path) for path in own if os.path.exists(path)]:
        raise CardError(f'{root} is a disk of this computer and not an SD card.')
    kind = file_system(root)
    if kind and kind not in FILE_SYSTEMS:
        raise CardError(f'The card is formatted as {kind.upper()}. The SummerCart64 needs FAT32 or exFAT.\n'
                        'Copy what you need off the card, format it as exFAT, and start again.')
    if not os.access(root, os.W_OK):
        raise CardError('The card is write protected. Look for a small switch on the side of the card or its adapter.')

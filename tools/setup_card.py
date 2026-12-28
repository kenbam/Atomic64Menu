#!/usr/bin/env python3
"""Gets an SD card ready for the menu: python setup_card.py D:

Put your games on the card first, in any folders. This adds the menu, descriptions, box art, playlists and the
list of games for Discover. Your games, saves, settings and playlists are never changed. Run it again after
adding games. Without a card it asks for one.
"""
import argparse
import collections
import concurrent.futures
import contextlib
import errno
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.dont_write_bytecode = True
sys.path[:0] = [os.path.join(HERE, name) for name in ('setup', 'covers', 'library', 'cheats', 'manuals')]

import emulators as emulator_data                                                       # noqa: E402
import games as game_data                                                               # noqa: E402
import manuals as manual_data                                                           # noqa: E402
import pictures as picture_data                                                         # noqa: E402
import project64                                                                        # noqa: E402
from card import CardError, SetupCard, check, find_cards                                # noqa: E402
from cheat_codes import write_list                                                       # noqa: E402
from make_cheat_files import clean                                                      # noqa: E402
from make_cover_pack import GAMES, SKIP, Card, find_covers, has_readable_name, key, read_header, read_pack, write_pack    # noqa: E402
from download import DownloadError                                                      # noqa: E402
import text_pack                                                                        # noqa: E402
from games_index import GamesIndex       # noqa: E402
from make_library_index import DISKS, MENU_FILES, build, is_from_menu, write_index                    # noqa: E402
from project import HOME_PAGE                                                           # noqa: E402

TEXTS_FILE = 'menu/texts.pack'
GAMES_FILE = 'menu/games.idx'      # The menu adds new games to its list with it
BOXES_FILE = 'menu/boxes.pack'
LARGE_BOXES_FILE = 'menu/boxes-large.pack'
LABELS_FILE = 'menu/labels-large.pack'
MENU_FILE = 'sc64menu.n64'
BUILD = re.compile(rb'Menu build (\d{4}-\d\d-\d\d \d\d:\d\d:\d\d)')    # From the Makefile
KNOWS_MARKS = b'knows marks in trivia'
TITLE = slice(0x20, 0x34)        # In the header of a ROM
FIRST_BYTES = (b'\x80\x37', b'\x37\x80', b'\x40\x12', b'\x12\x40')
ARCHIVES = ('.zip', '.7z', '.rar')
EMULATORS = {'.nes': 'neon64bu.rom', '.sfc': 'sodium64.z64', '.smc': 'sodium64.z64', '.gb': 'gb.v64', '.gbc': 'gbc.v64',
             '.sms': 'smsPlus64.z64', '.gg': 'smsPlus64.z64', '.sg': 'smsPlus64.z64', '.gen': 'atomic64genesis.z64', '.smd': 'atomic64genesis.z64',
             '.chf': 'Press-F.z64'}
DOCS = f'{HOME_PAGE}/blob/main/docs'
SHOWN = 12      # Names in each list at the end


class Rom:
    def __init__(self, path, code, title, check_code):
        self.path, self.code, self.title, self.check_code = path, code, title, check_code
        self.name = path.rsplit('/', 1)[-1]
        self.stem = os.path.splitext(self.name)[0]


class Library:
    """What is on the card. Nothing is opened for writing here."""

    def __init__(self, root):
        self.roms, self.disks, self.not_roms, self.archives, self.unreadable = [], [], [], [], []
        self.emulated = collections.Counter()
        for folder, folders, names in os.walk(root, onerror=lambda error: self.unreadable.append(os.path.relpath(error.filename, root))):
            folders[:] = sorted(name for name in folders if name.lower() not in SKIP and not name.startswith('.'))
            for name in sorted(names):
                self.add(root, os.path.join(folder, name), os.path.splitext(name)[1].lower())
            show(f'Looking for games: {len(self.roms)}')
        end_line()

    def add(self, root, path, kind):
        relative = os.path.relpath(path, root).replace(os.sep, '/')
        name = os.path.basename(path)
        if name.startswith('.') or relative.lower() in MENU_FILES:
            return
        if kind in GAMES and not has_readable_name(relative):
            self.unreadable.append(relative)
        elif kind in DISKS:
            self.disks.append(relative)
        elif kind in GAMES:
            try:
                code, title, check_code = read_header(path)
                with open(path, 'rb') as f:
                    is_rom = f.read(2) in FIRST_BYTES
            except OSError:
                self.unreadable.append(relative)
                return
            if is_rom:
                self.roms.append(Rom(relative, code, title, check_code))
            else:
                self.not_roms.append(relative)
        elif kind in ARCHIVES:
            self.archives.append(relative)
        elif kind in EMULATORS:
            self.emulated[EMULATORS[kind]] += 1


def show(text):
    """A line that the next one replaces."""
    if sys.stdout.isatty():
        print(f'\r{text:<70}', end='', flush=True)


def end_line():
    if sys.stdout.isatty():
        print()


def plural(count, word):
    return f'{count} {word}' + ('' if count == 1 else 's')


def megabytes(size):
    return f'{size / 1e6:.0f} MB' if size >= 1e6 else 'less than 1 MB'


def ask(question):
    """Returns None if nobody can answer."""
    if not sys.stdin.isatty():
        return None
    while True:
        try:
            answer = input(f'{question} (y/n) ').strip().lower()
        except EOFError:        # NUL looks like a terminal on Windows
            print()
            return None
        if answer[:1] in ('y', 'n'):
            return answer[0] == 'y'


def choose_card():
    cards = find_cards()
    if len(cards) == 1 and ask(f'Is {cards[0]} your SD card?'):
        return cards[0]
    if len(cards) > 1:
        print('Drives that can be taken out: ' + ', '.join(cards))
    if not sys.stdin.isatty():
        raise CardError('Which card? For example: python setup_card.py D:')
    return input('Where is your SD card? For example D: or /Volumes/N64\n> ').strip().strip('"')


def fix_root(root):
    """D: alone means the current folder of the drive on Windows."""
    return root + '\\' if os.name == 'nt' and len(root) == 2 and root[1] == ':' else root


def find_menu(option):
    for path in [option] if option else [os.path.join(HERE, MENU_FILE), os.path.join(HERE, '..', 'output', MENU_FILE)]:
        if os.path.isfile(path):
            with open(path, 'rb') as f:
                data = f.read()
            if data[:2] in FIRST_BYTES:
                return data
            raise CardError(f'{path} is not a menu file.')
    if option:
        raise CardError(f'There is no file {option}.')
    return None


def build_date(rom):
    """When a menu was built, to compare as text, or '' if it doesn't say."""
    found = BUILD.search(rom)
    return found[1].decode() if found else ''


def keep_menu(card, data):
    """Returns the name of the copy. No other copy is replaced."""
    count = 1
    while True:
        name = f'menu/sc64menu-before{f"-{count}" if count > 1 else ""}.n64'
        there = card.read(name)
        if there is None:
            card.put(name, data)
        if there in (None, data):
            return name
        count += 1


def write_menu(card, data, is_chosen):
    """Only a menu that the user chose replaces a newer one, or one that doesn't say how old it is.
    Returns the one that is on the card then, and what to say."""
    old = card.read(MENU_FILE)
    is_ours = old is not None and (old == data or card.is_ours(MENU_FILE, old))
    if old is not None and old != data and not is_chosen and (is_ours or old[TITLE] == data[TITLE]):
        there, here = build_date(old), build_date(data)
        if there > here:
            return old, f'on the card is newer than the one of this tool, so it stays. To go back to the older one, add --menu {MENU_FILE}'
        if not there and not is_ours:
            return old, f'on the card is damaged or from somewhere else, so it stays. To replace it, add --menu {MENU_FILE}'
    copy = keep_menu(card, old) if old and not is_ours else None
    result = card.write(MENU_FILE, data, generated=True)
    card.save_state()
    return data, f'replaces another one, which is now {copy}' if copy else \
        {'new': 'is on the card', 'updated': 'is updated', 'same': 'is up to date'}[result]


def write_made_new(card, relative, data, is_replaceable=lambda old: False):
    """Files that are made from what is on the card. If somebody made one with other options, a copy of it stays."""
    try:
        old = card.read(relative)
    except CardError:
        print(f'{relative} can\'t be read. It is made new.')
        old = None
    if old is not None and old != data and not card.is_ours(relative, old) and not is_replaceable(old):
        copy = '-before'.join(os.path.splitext(relative))
        card.put(copy, old)
        print(f'{relative} was changed or is not from this tool. It is made new, and the old one is now {copy}.')
    card.write(relative, data, generated=True)
    card.save_state()


def is_strange_pack(card, data):
    """Somebody else packed these texts, and the menu can read them."""
    try:
        text_pack.read_pack(data)
    except ValueError:
        print(f'{TEXTS_FILE} is damaged or from an older version. It is made new.')
        card.files.pop(TEXTS_FILE, None)
        return False
    return not text_pack.pack_flags(data) & text_pack.FROM_SETUP


def write_texts(card, data, menu):
    """menu: the one on the card. An older one would show the marks in front of the facts."""
    if menu and KNOWS_MARKS not in menu:
        print(f'The menu on the card is older than the texts of this tool, so {TEXTS_FILE} is not written. '
              f'Copy the {MENU_FILE} of the same release to the card and run this again.')
        return
    old = card.read(TEXTS_FILE)
    if old is not None and is_strange_pack(card, old):
        print(f'{TEXTS_FILE} is not from this tool, so it stays. For the texts of this tool, delete it and run this again.')
        return
    card.write(TEXTS_FILE, data, generated=True)
    card.save_state()


def wants(card, name, option, question, default=False):
    """Remembers the answer."""
    if option:
        return option == 'yes'
    if card.state.get(name) is None:
        card.state[name] = ask(question)
    return default if card.state[name] is None else card.state[name]


def without(card, name, option, what):
    chosen = option == 'no' or card.state.get(name) is False
    print(f'No {what}{", as you chose" if chosen else ""}. --{name} yes gets {"it" if name == "pictures" else "them"}.')


def download(card, name):
    """Returns the path, or None. Nothing else needs the pictures, so the setup goes on without them."""
    if card.dry_run and not picture_data.is_downloaded(name):
        print(f'{name} would be downloaded ({megabytes(picture_data.size_of_download(name))}). It is not in the numbers below.')
        return None
    try:
        return picture_data.download(name, lambda done, size: show(f'Downloading {name}: {done * 100 // size}%'))
    except DownloadError as error:
        print(f'\n{error}\nThe setup goes on without it.')
        return None
    finally:
        end_line()


def choose_pictures(card, option):
    """Returns where the pictures come from, or None."""
    if option not in (None, 'yes', 'no'):
        return picture_data.open_folder_or_zip(option)
    size = megabytes(picture_data.size_of_download(picture_data.PICTURES))
    if not wants(card, 'pictures', option, f'\nBox art, about {size}. Download it?'):
        without(card, 'pictures', option, 'box art')
        return None
    path = download(card, picture_data.PICTURES)
    return picture_data.ZipPictures(path) if path else None


def find_pictures(source, roms, known):
    """Returns {path on the card: function that returns the picture}"""
    found = {}
    for rom in roms if source else ():
        own = f'rom/{rom.check_code}'
        places = [(own, source.find(own))]
        if game_data.has_code(rom.code):
            places.append(('/'.join(rom.code), source.find_game(rom.code, known.like.get(rom.code))))
        elif homebrew := Card([]).directory(rom.code, rom.title):
            homebrew = homebrew[len('menu/metadata/'):]
            places.append((homebrew, source.find(homebrew)))
        if not any('boxart_front' in pictures for _, pictures in places):
            places.append(('/'.join(rom.code) if game_data.has_code(rom.code) else own, source.find_name(rom.stem)))
        for folder, pictures in places:
            for name, read in pictures.items():
                found.setdefault(f'menu/metadata/{folder}/{name}.png', read)
    return found


def write_boxes(card, option):
    size = megabytes(picture_data.size_of_download(picture_data.BOXES))
    write_box_pack(card, 'boxes', option, picture_data.BOXES, BOXES_FILE, 'large pictures of the boxes',
                   f'Large pictures of the boxes for the 3D view, with backs and sides, about {size}. Download them too?')


def write_large_boxes(card, option):
    """The menu only looks for them if it has the other file."""
    if picture_data.LARGE_BOXES not in picture_data.DOWNLOADS['files'] or not os.path.exists(card.path(BOXES_FILE)):
        return
    size = megabytes(picture_data.size_of_download(picture_data.LARGE_BOXES))
    write_box_pack(card, 'box-scans', option, picture_data.LARGE_BOXES, LARGE_BOXES_FILE, 'scans of the boxes to read them',
                   f'The fronts and backs so large that you can read them on a TV, about {size}. Download them too?')


def write_labels(card, option):
    if picture_data.LABELS in picture_data.DOWNLOADS['files']:
        size = megabytes(picture_data.size_of_download(picture_data.LABELS))
        write_box_pack(card, 'label-scans', option, picture_data.LABELS, LABELS_FILE, 'scans of the cartridge labels to read them',
                       f'The labels of the cartridges so large that you can read them, about {size}. Download them too?')


def write_box_pack(card, name, option, file, on_card, what, question):
    """One file with pictures. Another one that is there already stays."""
    size = picture_data.size_of_download(file)
    path = card.path(on_card)
    if os.path.exists(path):
        there = os.path.getsize(path)
        if there in (size, card.state.get('own ' + name)):       # Checking what is in it would take minutes on a slow card
            return
        if card.read_checksum(path) != card.files.get(on_card):
            card.state['own ' + name] = there       # Said once
            print(f'{on_card} is damaged or not from this tool, so it stays. For the one of this tool, delete it and add --{name} yes.')
            return
    if card.was_deleted(on_card) and not option:
        return
    if not wants(card, name, option, question):
        without(card, name, option, what)
        return
    if card.free() < card.needed([size]):
        print(f'The card is nearly full, so the {what} are left out.')
        return
    source = download(card, file)
    if source:
        with open(source, 'rb') as f:
            card.write(on_card, f.read())


def write_playlists(card, roms, again):
    """The menu finds the games in them itself. One without any game waits, and one that the user deleted stays away, unless it is wanted `again`."""
    owned = {rom.code[:3] for rom in roms}
    for folder in (os.path.join(HERE, 'playlists'), os.path.join(HERE, '..', 'playlists', 'examples')):
        if os.path.isdir(folder):
            for name in sorted(os.listdir(folder)):
                relative = f'Playlists/{name}'
                if name.endswith('.m3u') and (again or not card.was_deleted(relative)):
                    with open(os.path.join(folder, name), 'rb') as f:
                        data = f.read()
                    named = {code[:3] for codes in re.findall(r'#SC64_GAME=([\w,]+)', data.decode()) for code in codes.split(',')}
                    if not named or named & owned:
                        card.write(relative, data)
            return


def write_emulators(card, emulated, option):
    """For the games of other consoles on the card, or all of them if they are wanted. The ones of the user stay."""
    chosen = [name for name in emulator_data.DOWNLOAD['versions'] if name in emulated or option == 'yes']
    if chosen and (option == 'no' or not option and card.state.get('emulators') is False):
        without(card, 'emulators', option, 'emulators')
        return
    there = {}
    for name in chosen + [emulator_data.CREDITS] * bool(chosen):
        try:
            there[name] = emulator_data.state(card, name)
        except CardError as error:      # Nothing else needs the emulators
            print(f'\n{error}')
    paths = {name: f'{emulator_data.FOLDER}/{name}' for name in there}
    new = [name for name in chosen if there.get(name) == 'older' or there.get(name) == 'missing' and (option or not card.was_deleted(paths[name]))]
    if new:
        size = megabytes(emulator_data.size())
        if not wants(card, 'emulators', option, f'Emulators for the games of other consoles on the card, about {size}. Download them?'):
            without(card, 'emulators', option, 'emulators')
            return
        if card.dry_run and not emulator_data.is_downloaded():
            print(f'{emulator_data.ZIP} would be downloaded ({size}). It is not in the numbers below.')
            return
        try:
            files = emulator_data.download(lambda done, size: show(f'Downloading emulators: {done * 100 // size}%'))
        except DownloadError as error:
            print(f'\n{error}\nThe setup goes on without it.')
            return
        finally:
            end_line()
        # First the page that says whose work they are
        for name in [emulator_data.CREDITS] * (there.get(emulator_data.CREDITS) in ('missing', 'older')) + new:
            card.write(paths[name], files[name], generated=True)
    own = [name for name in chosen if there.get(name) == 'own']
    if own and option:
        print(f'{", ".join(own)} in {emulator_data.FOLDER} {"is" if len(own) == 1 else "are"} not from this tool and '
              f'{"stays" if len(own) == 1 else "stay"}. For {"the one" if len(own) == 1 else "those"} of this tool, delete '
              f'{"it" if len(own) == 1 else "them"} and add --emulators yes.')


def write_cheats(card, roms, folder):
    """Cheats for exactly the version of each ROM. A cheat file that is there already stays."""
    if not os.path.isdir(folder):
        raise CardError(f'There is no folder {folder}.')
    known = project64.read(folder)
    if not known:
        raise CardError(f'{folder} is not the folder Config/Cheats of Project64.')
    count, notes = 0, project64.read_notes()
    for rom in roms:
        path = rom.path[:-len(rom.name)] + rom.stem + '.datel.txt'
        if rom.check_code not in known or os.path.exists(card.path(path)) or card.was_deleted(path):
            continue
        cheats = clean(project64.convert(known[rom.check_code][1])[0], rom.code, collections.Counter())
        if cheats:
            try:
                card.write(path, write_list(cheats, notes.get(rom.check_code, '')).encode())
                count += 1
            except ValueError as error:
                print(f'Left out {path}: {error}')
    if not card.dry_run:
        print(f'Cheats for {plural(count, "more game")}.')


def write_manuals(card, option):
    """From a folder of the user, or the ones of a public set that fit the games on the card."""
    if option != 'yes' and not os.path.exists(option):
        raise CardError(f'There is no folder {option}.')
    manual_data.check_tools()
    if option != 'yes':
        manual_data.make(card.root, [option])
        return
    names = manual_data.choose(card.root)
    if not names:
        print('\nNo more manuals for the games on the card.')
        return
    size = sum(size for size, _ in names.values())
    print(f'\nManuals for {plural(len(names), "game")}, from archive.org/details/{manual_data.SET}: {megabytes(size)} to download.')
    if card.free() < len(names) * manual_data.SIZE_ON_CARD:
        raise CardError(f'The card needs about {megabytes(len(names) * manual_data.SIZE_ON_CARD)} for them, and has less.')
    paths = manual_data.download(names, os.path.join(HERE, 'setup', 'download', 'manuals'),
                                 lambda done, size: show(f'Downloading manuals: {done * 100 // size}%'))
    end_line()
    manual_data.make(card.root, paths)


def fit(card, pack, pictures, roms):
    """Leaves out pictures if the card is nearly full. Returns the pictures and what to say."""
    needed = card.needed([len(pack)]) + 1_000_000
    fronts = {path: read for path, read in pictures.items() if path.endswith('/boxart_front.png')}
    covers = 40_000 * len(roms)
    free = card.free()
    for choice, note in ((pictures, ''), (fronts, 'The card is nearly full, so only the fronts of the boxes are copied.'),
                         ({}, 'The card is nearly full, so no pictures are copied.')):
        new = [path for path in choice if not os.path.exists(card.path(path))]
        if needed + card.needed([40_000] * len(new)) + (covers if choice else 0) <= free:
            return choice, note
    raise CardError(f'The card is full. This needs {megabytes(needed)} more. Delete something, or move a few games to another card.')


def write_pictures(card, files):
    for done, (path, read) in enumerate(files.items(), 1):
        if done % 20 == 0:
            show(f'Writing pictures: {done * 100 // len(files)}%')
        try:
            card.write(path, read())
        except ValueError as error:
            print(f'Left out {path}: {error}')
    if len(files) >= 20:
        end_line()


def load_cover(root, relative):
    return Card([root]).load(relative)


def write_covers(card):
    """Covers whose picture did not change are taken from the old file, because making them takes a while.
    Returns the games without a cover, and the pictures that can't be read."""
    reader = Card([card.root])
    remembered, old = card.state.get('covers', {}), {}
    with contextlib.suppress(CardError):
        data = card.read('menu/covers.pack')
        if data and card.is_ours('menu/covers.pack', data):
            old = read_pack(data)

    wanted, checksums = {}, {}
    load, reader.load = reader.load, lambda relative: relative if reader.find(relative) else None
    found, missing = find_covers(reader, card.root)
    reader.load = load
    for value, relative in found.items():
        wanted.setdefault(relative, []).append(value)
    covers, new = {}, []
    for relative in wanted:
        try:
            checksums[relative] = card.read_checksum(reader.find(relative))
        except OSError as error:
            print(f'Left out {relative}: {error.strerror}')
            covers[relative] = None
            continue
        checksum, value = remembered.get(relative, (None, '0'))
        if checksum == checksums[relative] and int(value, 16) in old:
            covers[relative] = old[int(value, 16)]
        else:
            new.append(relative)

    if len(new) < 8:
        covers.update((relative, load_cover(card.root, relative)) for relative in new)
    else:
        with concurrent.futures.ProcessPoolExecutor() as pool:
            jobs = {pool.submit(load_cover, card.root, relative): relative for relative in new}
            for done, job in enumerate(concurrent.futures.as_completed(jobs), 1):
                covers[jobs[job]] = job.result()
                show(f'Making small covers: {done * 100 // len(new)}%')
        end_line()

    pack = {value: covers[relative] for value, relative in found.items() if covers[relative]}
    card.state['covers'] = {relative: (checksums[relative], f'{wanted[relative][0]:x}') for relative in wanted if covers[relative]}
    write_made_new(card, 'menu/covers.pack', write_pack(pack))
    return missing, [relative for relative in wanted if not covers[relative]]


def print_list(title, names, hint=''):
    if not names:
        return
    print(f'\n{title}')
    for name in names[:SHOWN]:
        print(f'  {name}')
    if len(names) > SHOWN:
        print(f'  and {len(names) - SHOWN} more')
    if hint:
        print(hint)


def print_missing(card, library, unknown, without_cover):
    print_list('These can\'t be read, or have a name that the menu can\'t show. Try to copy them to the card again:', library.unreadable)
    print_list('No description for these. They work all the same, and show the name of the file:', unknown)
    print_list('No cover for these:', without_cover, f'You can add your own: {DOCS}/19_gamepak_boxart.md')
    print_list('These are not N64 games, or are damaged:', library.not_roms)
    print_list('The menu does not start games in archives. Unpack these:', library.archives)
    emulators = [f'{name} (for {plural(count, "game")})' for name, count in library.emulated.items()
                 if not os.path.exists(card.path(f'menu/emulators/{name}'))
                 and not (name in ('gb.v64', 'gbc.v64') and os.path.exists(card.path('menu/emulators/atomic-gb.z64')))]
    print_list('Games of other consoles need an emulator in the folder menu/emulators:', emulators, f'{DOCS}/18_emulators.md')
    if library.disks and not os.path.isdir(card.path('menu/64ddipl')):
        print(f'\n{plural(len(library.disks), "64DD disk")} found. Disks need the IPL file of the 64DD in menu/64ddipl:\n{DOCS}/17_64dd.md')


def set_up(card, options):
    library = Library(card.root)
    if not library.roms and not library.disks:
        print('There are no N64 games on the card yet. Copy them to it, in any folders, and run this again.')
    print(plural(len(library.roms), 'game') + ' found.')

    known = game_data.Games()
    pack = game_data.pack(known)
    unknown = [rom.name for rom in library.roms if not game_data.has_code(rom.code) or not known.find(rom.code)]

    menu = find_menu(options.menu)
    source = choose_pictures(card, options.pictures) if library.roms else None
    playlists = wants(card, 'playlists', options.playlists, '\nAdd some playlists, such as Couch Party Night and Hidden Gems?', True)
    pictures, note = fit(card, pack, find_pictures(source, library.roms, known), library.roms)
    if note:
        print(note)

    print()
    if menu:
        there, result = write_menu(card, menu, options.menu)
        if not card.dry_run:
            print(f'The menu {result}.')
    else:
        there = card.read(MENU_FILE)
    if there is None:
        print(f'There is no {MENU_FILE} next to this tool. Copy it to the card yourself.')
    is_newer = menu and build_date(there) > build_date(menu)
    if not is_newer or not os.path.exists(card.path(TEXTS_FILE)):       # They are newer too
        write_texts(card, pack, there)
        card.write(GAMES_FILE, GamesIndex(known).data, generated=True)
        card.save_state()
    write_pictures(card, pictures)
    if source and options.pictures in (None, 'yes') or options.boxes or options.box_scans or options.label_scans:
        write_boxes(card, options.boxes)
        write_large_boxes(card, options.box_scans)
        write_labels(card, options.label_scans)
    if playlists:
        write_playlists(card, library.roms, options.playlists == 'yes')
    write_emulators(card, library.emulated, options.emulators)
    if options.cheats:
        write_cheats(card, library.roms, options.cheats)

    if card.dry_run:
        print(f'This was a test. It would write {plural(card.count["new"] + card.count["updated"], "file")} ({megabytes(card.bytes)}), '
              'and make the list of games and the small covers. Nothing was changed.')
        return
    without_cover, damaged = [], []
    if library.roms or library.disks:
        without_cover, damaged = write_covers(card)
        without_cover = [os.path.basename(path) for path in without_cover if not path.lower().endswith(DISKS)]
        try:
            index = write_index(*build(card.root, []))
        except ValueError as error:
            raise CardError(str(error)) from error
        write_made_new(card, 'menu/library.idx', index, is_from_menu)
        if options.manuals not in (None, 'no'):
            try:
                write_manuals(card, options.manuals)
            except DownloadError as error:
                print(f'\n{error}')
    print(f'{plural(card.count["new"], "new file")}, {card.count["updated"]} updated, {card.count["same"]} unchanged.')
    print_list('These were changed or are not from this tool, so they stay as they are:', card.kept,
               'For the ones of this tool, delete them and run this again. For playlists, add --playlists yes.')
    broken = {os.path.basename(path).lower() for path in library.not_roms + library.unreadable} | set(MENU_FILES)
    print_missing(card, library, unknown, [name for name in without_cover if name.lower() not in broken])
    print_list('These pictures are damaged. Delete them and run this again:', damaged)
    print('\nDone. Eject the card, put it in the SummerCart64 and turn the console on.')


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('card', nargs='?', help='the drive of the SD card, such as D: or /Volumes/N64')
    parser.add_argument('--pictures', metavar='yes|no|PATH', help='download box art, leave it out, or take it from this folder or zip')
    parser.add_argument('--boxes', choices=('yes', 'no'), help='download large pictures of the boxes for the 3D view, or leave them out')
    parser.add_argument('--box-scans', choices=('yes', 'no'), help='download the fronts and backs of the boxes so large that you can read them, or leave them out')
    parser.add_argument('--label-scans', choices=('yes', 'no'), help='download the labels of the cartridges so large that you can read them, or leave them out')
    parser.add_argument('--manuals', metavar='yes|no|PATH', help='make manuals from this folder of PDFs, or download the ones for your games')
    parser.add_argument('--playlists', choices=('yes', 'no'), help='add the ready playlists, or leave them out')
    parser.add_argument('--emulators', choices=('yes', 'no'), help='download emulators for games of other consoles, or leave them out')
    parser.add_argument('--cheats', metavar='FOLDER', help='add cheats from the folder Config/Cheats of Project64')
    parser.add_argument('--menu', metavar='FILE', help='the menu to copy, if it is not next to this tool')
    parser.add_argument('--dry-run', action='store_true', help='only show what it would do')
    parser.add_argument('--folder', action='store_true', help='the card is a folder on this computer, to copy to a card later')
    options = parser.parse_args()

    card = None
    try:
        root = fix_root(options.card or choose_card())
        check(root, options.folder)
        card = SetupCard(root, options.dry_run)
        set_up(card, options)
        return 0
    except (CardError, picture_data.PicturesError) as error:
        print(f'\n{error}', file=sys.stderr)
    except EOFError:
        print('\nWhich card? For example: python setup_card.py D:', file=sys.stderr)
    except KeyboardInterrupt:
        print('\nStopped. Nothing is broken. Run it again to go on.', file=sys.stderr)
    except OSError as error:
        full = error.errno == errno.ENOSPC
        print('\nThe card is full. Delete something and run this again.' if full else
              f'\nThe card can\'t be read or written: {error}\nCheck that it is still in the reader, then run this again.', file=sys.stderr)
    finally:
        if card and not card.dry_run and card.files:
            try:
                card.save_state()
            except OSError:
                pass
    return 1


if __name__ == '__main__':
    sys.stdout.reconfigure(errors='replace')
    result = main()
    if len(sys.argv) == 1 and sys.stdin.isatty():
        with contextlib.suppress(EOFError):
            input('\nPress Enter to close this.')       # After a double click the window closes at once
    sys.exit(result)

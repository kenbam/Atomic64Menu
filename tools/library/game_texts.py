"""What the menu knows about a game, from the same places in the same order. See game_texts.h and rom_metadata.c."""
import os
import re
import sys

import text_pack

MY_TEXTS = 'menu/my-texts'
METADATA = 'menu/metadata'
SPACE = ' \t\r\n\v\f'
# The first value of each wins.
NAMES = {
    'name': ('name', 'title'), 'publisher': ('author', 'publisher'), 'developer': ('developer', 'dev', 'studio'),
    'genre': ('genre', 'genres', 'category'), 'series': ('series', 'franchise'), 'hook': ('short-desc', 'short_desc', 'summary'),
}
NAME_OF = {spelling: name for name, spellings in NAMES.items() for spelling in spellings}
PLAYERS = ('players', 'player-count', 'player_count', 'playercount')
DATES = ('release-date', 'release_date')
YEARS = DATES + ('releaseyear', 'release-year', 'year')
MONTHS = ('jan', 'feb', 'mar', 'apr', 'may', 'jun', 'jul', 'aug', 'sep', 'oct', 'nov', 'dec')


def read_month_day(date):
    """Nov 30, 1999 or 30 November 1999 or 1999-11-30. The parts that are not there are 0."""
    if iso := re.match(r'(?:19|20)\d\d-(\d\d?)(?:-(\d\d?))?$', date.strip()):
        month, day = int(iso[1]), int(iso[2] or 0)
    else:
        name = re.search(r'\b(jan|feb|mar|apr|may|jun|jul|aug|sep|oct|nov|dec)[a-z]*\b', date, re.I)
        month = MONTHS.index(name[1].lower()) + 1 if name else 0
        number = re.search(r'\b(\d\d?)(?:st|nd|rd|th)?\b', date)
        day = int(number[1]) if name and number else 0
    return (month, day if day <= 31 else 0) if 1 <= month <= 12 else (0, 0)


def read_year(text):
    years = [int(year) for year in re.findall(r'(?=([0-9]{4}))', text)]
    return next((year for year in years if 1980 <= year <= 2099), None)


def first_number(text):
    number = re.match(r'[ \t]*([0-9]+)', text)
    return int(number[1]) if number else 0


def read_players(text):
    """1-4, >=2, <=4, up to 4, 2+ or 4. Returns (least, most), or None."""
    text = text.lower()
    for start, least in (('>=', None), ('<=', 1), ('up to ', 1)):
        if text.startswith(start) and (number := first_number(text[len(start):])):
            return (number, 99) if least is None else (1, number)
    numbers = []
    for number in map(int, re.findall('[0-9]+', text)):
        if number == 0:
            break
        numbers.append(number)
    if not numbers:
        return None
    if '+' in text:
        return numbers[0], 99
    return min(numbers[:2]), max(numbers[:2])


def read_ini(text, facts):
    """Adds what metadata.ini says and `facts` does not have yet. Returns the names of files with a description."""
    section, descriptions = '', []
    for line in text.lstrip('\ufeff').split('\n'):
        line = line.strip(SPACE)
        if line[:1] == '[':
            if ']' in line:
                section = line[1:line.index(']')].strip(SPACE).lower()
            continue
        if line[:1] in ('', ';', '#') or '=' not in line:
            continue
        name, value = (part.strip(SPACE) for part in line.split('=', 1))
        name = name.lower()
        if section == 'curated' and name in ('description', 'full_description'):
            descriptions.append(value)
        if section not in ('meta', 'metadata') or not value:
            continue
        if name == 'long-desc':
            descriptions.append(value)
        elif name in NAME_OF:
            facts.setdefault(NAME_OF[name], value)
        elif name in PLAYERS and 'most' not in facts and (players := read_players(value)):
            facts['least'], facts['most'] = players
        elif name in ('players-min', 'players_min'):
            facts.setdefault('least', first_number(value))
        elif name in ('players-max', 'players_max'):
            facts.setdefault('most', first_number(value))
        elif name in YEARS:
            if 'year' not in facts and (year := read_year(value)):
                facts['year'] = year
            if name in DATES:
                facts.setdefault('date', read_month_day(value))
    return descriptions + ['description.txt']


class GameTexts:
    """The texts on a card. `find` returns the path of a file on it, or None."""

    def __init__(self, find):
        self.find, self.pack, self.first = find, {}, False
        if path := find('menu/texts.pack'):
            try:
                with open(path, 'rb') as f:
                    data = f.read()
                self.pack, self.first = text_pack.read_pack(data), text_pack.pack_flags(data) & text_pack.COMES_FIRST
            except (OSError, ValueError) as error:     # The menu ignores it too
                print(f'{path}: {error}', file=sys.stderr)

    def places(self, code, check_code):
        """Returns (whether it is for this exact ROM, what the pack has, a folder or None) for each place."""
        def place(of_rom, folder, key):
            packed = self.pack.get(key, {})
            return of_rom, packed, None if packed and self.first else folder

        places = [(True, {}, f'{MY_TEXTS}/{check_code}'), place(True, f'{METADATA}/rom/{check_code}', int(check_code, 16))]
        if len(code) == 4 and '\0' not in code:
            places.append((False, {}, f'{MY_TEXTS}/{code}'))
            places += [place(False, f'{METADATA}/{"/".join(code[:length])}', text_pack.code_key(code[:length])) for length in (4, 3)]
            places.append((False, text_pack.other_region(self.pack, code), None))
        return places

    def read(self, folder, name):
        path = self.find(f'{folder}/{name}') if folder else None
        if not path or not os.path.isfile(path):
            return None
        with open(path, encoding='utf-8', errors='replace') as f:
            return f.read()

    def collect(self, places):
        """Returns the facts from these places, until there is a name and a description. The player's folder may only have one text."""
        facts, has_description = {}, False
        for _, packed, folder in places:
            try:
                own = self.read(folder, text_pack.INI) or ''
            except OSError as error:        # Like the menu, which doesn't show the facts of another game for this one
                print(f'{folder}/{text_pack.INI}: {error.strerror}', file=sys.stderr)
                break
            for name in read_ini(own, facts) + read_ini(packed.get(text_pack.INI, ''), facts):
                try:
                    text = self.read(folder, name)
                except OSError:
                    text = 'unreadable'
                has_description = has_description or bool(packed.get(name) if text is None else text)
            is_mine = folder and folder.startswith(MY_TEXTS)
            if not is_mine and facts.get('name') and (facts.get('hook') or has_description):
                break
        return facts

    def facts(self, code, check_code):
        return self.collect(self.places(code, check_code))

    def facts_of_rom(self, code, check_code):
        """Without those that only belong to the game code, which a hack shares with its original."""
        return self.collect(place for place in self.places(code, check_code) if place[0])

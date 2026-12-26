"""What is known about each game (games.json), and its texts for menu/texts.pack.

releases.json has the versions for other countries, with what is different: the name, the date, sometimes a text. The rest comes
from the game with the same letters, or from the one in "like" if that has other letters."""
import json
import os

import text_pack

HERE = os.path.dirname(os.path.abspath(__file__))
REGIONS = 'EPJUA'       # The order in which the menu looks for another region
MORE_REGIONS = REGIONS + 'XYZDFIS'
# The texts of a game page. Each is a file of its own on the card.
TEXTS = {'description': ('long-desc', 'curated_description.txt'), 'hook': ('hook', 'hook.txt'), 'warnings': ('warnings', 'warnings.txt'),
         'notable': ('notable', 'notable.txt'), 'trivia': ('trivia', 'trivia.txt'), 'reception': ('reception', 'reception.txt'), 'tags': ('tags', 'tags.txt')}
FACTS = {'name': 'name', 'publisher': 'author', 'developer': 'developer', 'year': 'release-year', 'date': 'release-date', 'players': 'players', 'genre': 'genre',
         'series': 'series', 'esrb': 'esrb', 'age': 'age-rating', 'hook': 'short-desc'}


class Games:
    def __init__(self, path=os.path.join(HERE, 'games.json'), releases=os.path.join(HERE, 'releases.json')):
        self.by_code, self.changes, self.like = {}, {}, {}
        if os.path.exists(path):
            with open(path, encoding='utf-8') as f:
                games = json.load(f)
            for game in games:
                common = {name: value for name, value in game.items() if name != 'codes'}
                for code, own in game['codes'].items():
                    self.by_code[code] = {**common, **own}
        if os.path.exists(releases):
            with open(releases, encoding='utf-8') as f:
                self.add_releases(json.load(f))

    def add_releases(self, releases):
        found, changes_only = {}, {}
        for code, own in releases.items():
            changes = dict(own)
            self.like[code] = like = changes.pop('like', None)
            if game := self.by_code.get(code):      # Only what is missing there
                game.update((name, value) for name, value in changes.items() if not game.get(name))
            else:
                found[code] = {**(self.by_code.get(like) or self.find(code) or {}), **changes}
                if not like and 'description' not in changes:
                    changes_only[code] = changes
        self.by_code.update((code, game) for code, game in found.items() if game.get('name'))
        # The menu takes the rest from the first of these regions by itself, so that one has to be complete.
        first = {code: next((code[:3] + region for region in REGIONS if code[:3] + region in self.by_code), None) for code in changes_only}
        self.changes = {code: changes for code, changes in changes_only.items() if first[code] and code not in first.values()}

    def find(self, code):
        """The game with this code, or the same game from another region."""
        return next((self.by_code[code[:3] + region] for region in code[3:] + MORE_REGIONS if code[:3] + region in self.by_code), None)


def has_code(code):
    """Homebrew has the letters ED instead of a code of its own."""
    return len(code) == 4 and code.isascii() and code.isalnum() and code[1:3] != 'ED'


def folder(code):
    return 'menu/metadata/' + '/'.join(code)


def texts(game):
    """Returns the texts of a game as {name: text}, with the names that they would have in menu/metadata."""
    lines = ['[meta]'] + [f'{name} = {game[fact]}' for fact, name in FACTS.items() if game.get(fact)]
    found = [text for text in TEXTS if game.get(text)]
    if 'description' in found:
        lines.append(f'long-desc = {TEXTS["description"][1]}')
    lines += ['', '[curated]'] + [f'{TEXTS[text][0]} = {TEXTS[text][1]}' for text in found if text != 'description']
    return {text_pack.INI: '\n'.join(lines), **{TEXTS[text][1]: game[text] for text in found}}


def key_of(code):
    """Of a game code, or of the check code of one exact ROM."""
    return int(code, 16) if len(code) == 16 else text_pack.code_key(code)


def pack(games):
    """The file for all games, so that a game that is added later has its texts already."""
    return text_pack.write_pack({key_of(code): texts(games.changes.get(code, game)) for code, game in games.by_code.items()}, text_pack.FROM_SETUP)

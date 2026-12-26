"""What is known about each game (games.json), and the files for it in menu/metadata."""
import json
import os

HERE = os.path.dirname(os.path.abspath(__file__))
REGIONS = 'EPJUA'       # The order in which the menu looks for another region
# The texts of a game page. Each is a file of its own on the card.
TEXTS = {'description': ('long-desc', 'curated_description.txt'), 'hook': ('hook', 'hook.txt'), 'warnings': ('warnings', 'warnings.txt'),
         'notable': ('notable', 'notable.txt'), 'trivia': ('trivia', 'trivia.txt'), 'reception': ('reception', 'reception.txt')}
FACTS = {'name': 'name', 'publisher': 'author', 'developer': 'developer', 'year': 'release-year', 'players': 'players', 'genre': 'genre',
         'series': 'series', 'esrb': 'esrb', 'age': 'age-rating', 'hook': 'short-desc'}


class Games:
    def __init__(self, path=os.path.join(HERE, 'games.json')):
        self.by_code = {}
        if os.path.exists(path):
            with open(path, encoding='utf-8') as f:
                games = json.load(f)
            for game in games:
                common = {name: value for name, value in game.items() if name != 'codes'}
                for code, own in game['codes'].items():
                    self.by_code[code] = {**common, **own}

    def find(self, code):
        """The game with this code, or the same game from another region."""
        for region in code[3:] + REGIONS:
            if code[:3] + region in self.by_code:
                return self.by_code[code[:3] + region]
        return None


def has_code(code):
    """Homebrew has the letters ED instead of a code of its own."""
    return len(code) == 4 and code.isascii() and code.isalnum() and code[1:3] != 'ED'


def folder(code):
    return 'menu/metadata/' + '/'.join(code)


def files(code, game):
    """Returns the files of a game as {path: content}."""
    lines = ['[meta]'] + [f'{name} = {game[fact]}' for fact, name in FACTS.items() if game.get(fact)]
    texts = [text for text in TEXTS if game.get(text)]
    if 'description' in texts:
        lines.append(f'long-desc = {TEXTS["description"][1]}')
    lines += ['', '[curated]'] + [f'{TEXTS[text][0]} = {TEXTS[text][1]}' for text in texts if text != 'description']
    result = {f'{folder(code)}/metadata.ini': '\n'.join(lines) + '\n'}
    result.update((f'{folder(code)}/{TEXTS[text][1]}', game[text] + '\n') for text in texts)
    return {path: content.encode() for path, content in result.items()}

"""Turns the names of cheat databases into names for a list on a TV."""
import os
import re

# Words that need what follows them: "Infinite\\Lives" is "Infinite Lives"
VERBS = ('infinite', 'have', 'have all', 'have infinite', 'have max', 'have infinite max', 'max', 'infinite max', 'all', 'unlimited', 'have unlimited', 'multi-max', 'access', 'access all', 'enable',
         'unlock', 'activate', 'always have', 'always', 'always special', 'gain access to', 'instant', 'open', 'no', 'super max', 'multi max', 'press gs', 'slow', 'fast', 'have 1',
         'press r', 'press l')
# Folders that say nothing
EMPTY = re.compile(r'(mod section|misc|(.* )?options|other|enable unused cheats|.* codes|.*cheat unlock|selection)', re.I)
KEEP = ('WCW', 'NASCAR', 'MIRV')
PLAYER = re.compile(r'(player|p) ?(\d)(?: only)?', re.I)
FIXES = {
    "Fairie's Wind": "Farore's Wind", "Fairies Wind": "Farore's Wind", 'Lon Raunch': 'Lon Ranch', 'Gannons': "Ganon's", 'Gannon': 'Ganon', "Bombchu's": 'Bombchus', "Jiggy's": 'Jiggies',
    'Hoover Boots': 'Hover Boots', 'Cant be': "Can't Be", 'Multi Player': 'Multiplayer', 'Multi-Player': 'Multiplayer', 'Unlimited': 'Infinite', 'Inf': 'Infinite',
}
TAG = re.compile(r'</?[a-z]+>', re.I)


def read_spelling(path):
    """[(start of the file name, pattern, right)] from spelling.txt, phrases before single words."""
    corrections, game = [], ''
    with open(path, encoding='utf-8') as f:
        for line in f:
            line = line.strip()
            if line.startswith('['):
                game = line.strip('[]')
            elif line and line[0] != '#':
                wrong, right = line.split(' = ')
                # "." at the end belongs to a shortened word
                pattern = re.compile(rf"(?<![\w']){re.escape(wrong)}(?!\w)", 0 if wrong.isupper() else re.I)
                corrections.append((game, pattern, right))
    return sorted(corrections, key=lambda c: -len(c[1].pattern))


SPELLING = read_spelling(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'spelling.txt'))


def like(right, wrong):
    """The right words with the capitals of the wrong ones."""
    if right != right.lower():
        return right
    models = wrong.split()
    return ' '.join(word[:1].upper() + word[1:] if models[min(i, len(models) - 1)][0].isupper() else word
                    for i, word in enumerate(right.split()))


def correct_spelling(text, game=''):
    for start, pattern, right in SPELLING:
        if game.startswith(start):
            text = pattern.sub(lambda m: like(right, m[0]), text)
    return re.sub(r'\b(Player )?P([1-4])\b', r'Player \2', text)


def correct_name(text, game=''):
    """Corrects a name from an old list and leaves what it says as it is."""
    text = re.sub(r'<br>', ' ', text, flags=re.I)
    text = TAG.sub('', text)
    text = re.sub(r'(?<=\w)(?=\((?!s\)))|(?<=\))(?=\()', ' ', text)      # "Cash(All Levels)", but not "Cap(s)"
    text = re.sub(r',(?=[^\s\d])', ', ', text)
    text = re.sub(r'(?<=[a-z]):(?=[A-Z])', ': ', text)
    text = re.sub(r'\*(\w+)\*', r'\1', text)                             # "*FAKE*"
    text = re.sub(r'(?<=\S)[\s*]+$', '', text)
    text = re.sub(r'\(\s+', '(', re.sub(r'\s+\)', ')', re.sub(r'\s+', ' ', text)))
    text = correct_spelling(text, game)
    return text[:1].upper() + text[1:]


def without_part(path):
    """('A\\\\B', True) for 'A\\\\Part 2\\\\B': some cheats are split, and only work with all of their parts."""
    short = re.sub(r'\\?\bPart ?\d\b\s*', '', path, flags=re.I)
    return short, short != path


def tidy(text):
    text = re.sub(r'^[*"+\s[]+|[*#.?!\s]+$|[{}]|\(\?\)', '', text).strip()
    text = re.sub(r'\s*[\[(](V|v|Rev ?)?1\.[0-9][\])]|\s*\((U|E|J|USA)\)', '', text)
    text = re.sub(r'\s*\((All Levels|M|(GS|Cheat Device|GameShark|Use This Code)[^)]*)\)', '', text, flags=re.I)
    text = re.sub(r"\b[A-Z]{4,}('S)?\b", lambda m: m[0].capitalize() if m[0] not in KEEP else m[0], text)
    text = text.replace('&', ' and ')
    text = correct_spelling(text)
    for wrong, right in FIXES.items():
        text = re.sub(rf"\b{re.escape(wrong)}(?![\w'])\.?", right, text)
    text = re.sub(r',(?=[^\s\d])', ', ', text)
    text = re.sub(r'(?<!^) (Modifier|Modifer)\b', '', text, flags=re.I)
    text = re.sub(r'^(Infinite|Max) (Always|Infinite|Max|All) ', r'\2 ', text, flags=re.I)
    return re.sub(r'\s+', ' ', text).strip(' ,;-')


def plain_name(path):
    """'Pac-Man\\Infinite\\Lives\\Player 1' is 'Infinite Lives, Pac-Man, Player 1'."""
    after, parts = [], []
    for part in path.split('\\'):
        part = part.strip()
        slot = re.fullmatch(r'\[Slot ([A-D1-4]) Codes\]', part, re.I)
        if slot:
            after.append('File ' + slot[1])
        elif PLAYER.fullmatch(part):
            after.append('Player ' + PLAYER.fullmatch(part)[2])
        elif part:
            parts.append(re.sub(r'\[([^]]*)\] ?', r'\1 ', part).strip())
    if len(parts) > 1:
        kept = [p for p in parts[:-1] if not EMPTY.fullmatch(p)]
        last = parts[-1]
        kept = [p for i, p in enumerate(kept) if not (kept + [last])[i + 1].lower().startswith(p.lower().rstrip('s') + ' ')]
        parts = kept + [last] if kept or ' ' in last else parts
    start = next((i for i, p in enumerate(parts[:-1]) if p.lower() in VERBS), None)
    if start is None:
        start = next((i for i, p in enumerate(parts) if p.lower().split()[0] in ('infinite', 'max', 'unlock', 'no', 'all')), 0)
    where, parts = parts[:start], parts[start:]
    text = ''
    for part in parts:
        text += (' ' if text and glue else ', ' if text else '') + part
        glue = part.lower() in VERBS or part.lower().split()[-1] in ('with', 'make')
    text = ', '.join([text] + where + after) if text else ', '.join(where + after)
    text = re.sub(r'^Have (?=(All|Infinite|Max|Level Select|Debug|Access|Maximum|Unlimited|\d+ )\b)', '', text, flags=re.I)
    text = tidy(text)
    return text[:1].upper() + text[1:]


# Project64 lost the first letters of these
OPTION_FIXES = {
    'riforce FMV': 'Triforce', 'ire FMV': 'Fire', 'anondorf FMV': 'Ganondorf', 'lanet Making FMV': 'Planet Making', 'ore Triforce FMV': 'More Triforce',
    'nding': 'Ending', 'o Points': 'No Points', 'ero Points': 'Zero Points',
}


def option_name(text):
    text = tidy(OPTION_FIXES.get(text, text))
    return text[:1].upper() + text[1:]

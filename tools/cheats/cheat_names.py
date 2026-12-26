"""Turns the names of cheat databases into names for a list on a TV."""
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
# What the authors of the database mistyped
SPELLING = dict(pair.split(':') for pair in (
    'allways:always apear:appear balltlelord:battlelord castel:castle chamipionship:championship champsionship:championship charcters:characters citadell:citadel crafy:crafty '
    'defualt:default desrt:desert diffuculty:difficulty equiped:equipped forrest:forest goalith:goliath hankerchief:handkerchief infinate:infinite infinito:infinite infinte:infinite '
    'invincibillity:invincibility invisble:invisible ivincible:invincible lazer:laser lazers:lasers lightening:lightning mote:moat novalty:novelty ouside:outside parrakary:parakarry '
    'plater:player pointa:points recption:reception remaning:remaining riffle:rifle sheild:shield slighty:slightly techinque:technique tounament:tournament tournment:tournament '
    'treausre:treasure tresure:treasure wierd:weird windwill:windmill worshop:workshop').split())


def without_part(path):
    """('A\\\\B', True) for 'A\\\\Part 2\\\\B': some cheats are split, and only work with all of their parts."""
    short = re.sub(r'\\?\bPart ?\d\b\s*', '', path, flags=re.I)
    return short, short != path


def like(word, model):
    return word[0].upper() + word[1:] if model[0].isupper() else word


def tidy(text):
    text = re.sub(r'^[*"+\s[]+|[*#.?!\s]+$|[{}]|\(\?\)', '', text).strip()
    text = re.sub(r'\s*[\[(](V|v|Rev ?)?1\.[0-9][\])]|\s*\((U|E|J|USA)\)', '', text)
    text = re.sub(r'\s*\((All Levels|M|(GS|Cheat Device|GameShark|Use This Code)[^)]*)\)', '', text, flags=re.I)
    text = re.sub(r"\b[A-Z]{4,}('S)?\b", lambda m: m[0].capitalize() if m[0] not in KEEP else m[0], text)
    text = text.replace('&', ' and ')
    text = re.sub(r'[A-Za-z]{4,}', lambda m: like(SPELLING.get(m[0].lower(), m[0]), m[0]), text)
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

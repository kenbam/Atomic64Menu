#!/usr/bin/env python3
"""wander.py SEED MINUTES > SCRIPT: goes through the menu like a person, with pauses, the stick, and games that start.

`fuzz` in a script presses a random button every 5 fields. It never waits until something is loaded, never uses the stick,
and never sees the screensaver. This does all of it, and often leaves a page while it is still loading.
"""
import random
import sys

rng = random.Random(int(sys.argv[1]))
fields_left = float(sys.argv[2]) * 3600


def put(line, fields=0):
    global fields_left
    print(line)
    fields_left -= fields


def press(button, hold=3, wait=20):
    put(f'press {button} {hold} {wait}', hold + wait)


def pause():
    """Mostly too short for what is loading, sometimes long enough."""
    return rng.choice([1, 2, 4, 8, 15, 30, 30, 60, 120, 240])


def home():
    for _ in range(rng.randint(3, 6)):
        press('B', 3, rng.choice([4, 10, 25, 40]))


def tabs():
    for _ in range(rng.randint(1, 8)):
        press(rng.choice(['CR', 'CR', 'CL']), 3, pause())


def scroll():
    for _ in range(rng.randint(1, 6)):
        press(rng.choice(['D', 'D', 'D', 'U', 'R', 'L', 'CD', 'CU']), rng.choice([3, 3, 20, 60, 150]), pause())


def files():
    """Into the first folder of the card. The next ones have fewer games."""
    home()
    press('CL', 3, 20)
    press('A', 4, pause())
    if rng.random() < 0.6:
        press('Z', 3, pause())
    scroll()


def box():
    press('Z', 3, pause())
    for _ in range(rng.randint(0, 8)):
        press(rng.choice(['SR', 'SL', 'SU', 'SD', f'X{rng.randint(-80, 80)}+Y{rng.randint(-80, 80)}', 'RT', 'LT', 'CU', 'CD']), rng.randint(2, 90), pause())
    press(rng.choice(['B', 'Z']), 3, pause())


def manual():
    press('LT', 3, pause())
    for _ in range(rng.randint(0, 12)):
        press(rng.choice(['R', 'R', 'R', 'L', 'A', 'CD', 'CU', 'SR', 'SD', 'RT', 'LT', 'START', 'D']), rng.choice([3, 3, 20, 60]), pause())
    press('B', 3, 10)
    press('B', 3, pause())


def cheats():
    press('START', 3, pause())
    for _ in range(rng.randint(0, 6)):
        press(rng.choice(['D', 'U', 'A', 'R', 'L']), 3, pause())
    press('B', 3, pause())


def options():
    press('RT', 3, pause())
    for _ in range(rng.randint(0, 5)):
        press(rng.choice(['D', 'U', 'D']), 3, rng.randint(2, 20))
    if rng.random() < 0.3:
        press('A', 3, pause())
    press('B', 3, pause())


def game():
    """Open and close games, quickly or not."""
    if rng.random() < 0.7:
        files()
    for _ in range(rng.randint(1, 6)):
        press('A', 3, pause())
        for _ in range(rng.randint(0, 4)):
            rng.choice([box, box, manual, cheats, options, lambda: press(rng.choice(['L', 'R', 'D', 'U']), 3, pause())])()
        press('B', 3, pause())
        press(rng.choice(['D', 'U', 'R', 'L', 'LT']), rng.choice([3, 3, 30]), pause())


def start_game():
    files()
    press('A', 3, pause())
    if rng.random() < 0.5:
        box()
    press('A', 3, rng.choice([600, 900]))
    put('menu')
    put('wait 500', 500)


def settings():
    """Looks, themes, backgrounds, music, screensavers, players. Changes what it finds."""
    home()
    press('START', 3, 30)
    press('D', 3, 10)
    press('A', 3, pause())
    for _ in range(rng.randint(1, 5)):
        for _ in range(rng.randint(0, 3)):
            press('CD', 3, rng.randint(2, 20))
        for _ in range(rng.randint(0, 5)):
            press('D', 3, rng.randint(2, 20))
        press('A', 3, pause())
        for _ in range(rng.randint(0, 6)):
            press(rng.choice(['D', 'U']), 3, pause())
        press(rng.choice(['A', 'A', 'B']), 3, pause())
    home()


def look():
    """The look is the first setting."""
    home()
    press('START', 3, 30)
    press('D', 3, 10)
    press('A', 3, 40)
    press('A', 3, 30)
    for _ in range(rng.randint(1, 5)):
        press(rng.choice(['D', 'U']), 3, pause())
    press(rng.choice(['A', 'A', 'A', 'B']), 3, pause())
    home()


def start_menu():
    home()
    press('START', 3, pause())
    for _ in range(rng.randint(0, 7)):
        press('D', 3, rng.randint(2, 10))
    press('A', 3, pause())
    for _ in range(rng.randint(0, 6)):
        press(rng.choice(['D', 'U', 'L', 'R', 'A', 'CR']), 3, pause())
    home()


def change_player():
    """With more than one player, the last row of the menu behind Start."""
    home()
    press('START', 3, 20)
    for _ in range(6):
        press('D', 3, 4)
    press('A', 3, pause())
    for _ in range(rng.randint(0, 4)):
        press(rng.choice(['R', 'L']), 3, pause())
    press(rng.choice(['A', 'A', 'B']), 3, pause())


def new_player():
    """Players is the first setting of the fourth group."""
    home()
    press('START', 3, 20)
    press('D', 3, 4)
    press('A', 3, 40)
    for _ in range(3):
        press('CD', 3, 6)
    press('A', 3, pause())
    for _ in range(rng.randint(1, 4)):
        press('R', 3, 6)
    press('A', 3, 40)
    for _ in range(2):      # The first time it asks for two names
        for _ in range(rng.randint(1, 5)):
            press(rng.choice(['R', 'D', 'L', 'U']), 3, 4)
            press('A', 3, rng.randint(2, 20))
        press('START', 3, pause())
    press('B', 3, pause())
    home()


def safe_start():
    """Z held while the menu starts. After that, a normal start again."""
    put('menu')
    press('Z', 420, 60)
    press('A', 3, pause())
    for _ in range(rng.randint(1, 3)):
        rng.choice([tabs, scroll, game, look])()
    put('menu')
    put('wait 500', 500)


def saver():
    """The card starts it after 20 s. Leave it at any time, also just when it comes."""
    put(f'wait {1200 + rng.choice([-20, -5, 0, 2, 5, 10, 20, 60, 300, 900, 2500])}', 1500)
    press(rng.choice(['B', 'A', 'L', 'R', 'SR']), 3, pause())


def rest():
    put(f'wait {rng.choice([60, 200, 600])}', 200)


put('wait 700', 700)
kinds = [(game, 10), (files, 4), (tabs, 5), (look, 5), (settings, 3), (start_menu, 2), (saver, 3), (start_game, 1), (rest, 2),
         (change_player, 2), (new_player, 1), (safe_start, 1)]
number = 0
while fields_left > 0:
    number += 1
    kind = rng.choices([k for k, _ in kinds], [w for _, w in kinds])[0]
    put(f'mark {number}-{kind.__name__}')
    kind()
    if number % 12 == 0:
        put(f'shot n{number}')
put('shot end')
put('quit')

"""The plans, and the layout of src/suspend/auto/auto.h."""
import struct

PLAN, STATUS, NOTES, REGISTERS, SUMS = 0x3FD0000, 0x3FD4000, 0x3FD5000, 0x3FDD000, 0x3FDE000
NOTE_SIZE, NOTES_MAX = 80, 400
PICTURES, PICTURE_SIZE = 0x2800000, 0x50000
MENU_PICTURE, MENU_PICTURE_SIZE = 0x2B20000, 0xA0000
STATE = 0x2BE0000
CART_FILE_SIZE = 0x3FE0000
PLAN_MAGIC, STATUS_MAGIC, VERSION = 0x504C414E, 0x53544154, 3
RUNS_MAX, STEPS_MAX, PATH_LENGTH = 8, 200, 128

KINDS = {
    1: 'the menu starts', 2: 'the menu kept the state', 3: 'the page of the game', 4: 'the menu starts the game', 5: 'the menu is stuck',
    6: 'nothing left to start', 10: 'the panel stays shut, the game saves', 11: 'the panel opens', 12: 'the panel closes',
    13: 'the panel cannot leave the game', 14: 'the game reads the controller', 15: 'the game asks for a Controller Pak', 16: 'the panel does not open',
    20: 'it suspends', 21: 'the state is stored', 22: 'the game goes on instead of being suspended',
    23: 'it goes on', 24: 'the game is back', 25: 'it cannot go on', 26: 'no clean moment',
}
MENU_STARTED, KEPT, PAGE, STARTS_GAME, STUCK, IDLE = 1, 2, 3, 4, 5, 6
REFUSED, OPENED, CLOSED, CANNOT_LEAVE, READS, ASKED_PAK = 10, 11, 12, 13, 14, 15
SUSPENDS, SUSPENDED, SUSPEND_ENDED, GOES_ON, WENT_ON, CANNOT_GO_ON, GAVE_UP = 20, 21, 22, 23, 24, 25, 26
FAILURES = (STUCK, CANNOT_LEAVE, SUSPEND_ENDED, CANNOT_GO_ON, GAVE_UP, ASKED_PAK)

A, B, Z, START = 0x8000, 0x4000, 0x2000, 0x1000
CONTINUE, SUSPEND, EXIT = 0, 1, 2
MUST_GO_ON, NEW_SAVE, PAKS_ARE_COPIES = 1, 2, 4       # Of a run


def press(seconds, buttons=0, x=0, y=0):
    return struct.pack('>BBHHbbIII', 0, 0, round(seconds * 100), buttons, x, y, 0, 0, 0)


def wait(seconds):
    return press(seconds)


def choose(choice, limit=20):
    """Open the panel and choose a row."""
    return struct.pack('>BBHHbbIII', 1, choice, limit * 100, 0, 0, 0, 0, 0, 0)


def tap_until(buttons, address, mask, value, limit):
    return struct.pack('>BBHHbbIII', 2, 0, limit * 100, buttons, 0, 0, address, mask, value)


class Mario:
    """Super Mario 64 (USA). A new save, from the title to the castle grounds."""
    file = 'Super Mario 64 (USA)'
    asks_for_paks = False
    level, action = 0x8032DDF8, 0x8033B17C
    start = [
        tap_until(START, level, 0xFFFF0000, 0x00100000, 120),
        tap_until(A, action, 0xFFFFFFFF, 0x0C400201, 150),      # Mario stands, the texts are over
        press(1.5, y=80), wait(1),
    ]
    save = [choose(CONTINUE)]       # The game writes its save when it starts without one
    save_address, save_size = 0x5002000, 512
    # The buttons that open the panel pause the game
    play = [wait(1), press(0.1, START), wait(0.5), press(1.5, x=80), press(0.2, A), wait(2), press(1, y=-80), wait(1)]


MASH = [press(0.1, START), wait(2.5), press(0.1, A), wait(2.5)]


class AnyGame:
    """Presses buttons until something plays. The game doesn't save, so there is no part 4."""
    asks_for_paks = False       # In the emulator, with a pak in each port. A game with True never runs on a console.
    start = MASH * 10
    play = [wait(1), press(0.1, A), wait(3), press(0.1, A), wait(2)]
    save_address, save_size = 0x3FE0000, 0x20000


class DrMario(AnyGame):
    file = 'Dr. Mario 64 (USA)'


class HarvestMoon(AnyGame):
    file = 'Harvest Moon 64 (USA)'


class MischiefMakers(AnyGame):
    file = 'Mischief Makers (USA) (Rev 1)'


class OgreBattle(AnyGame):
    file = 'Ogre Battle 64 - Person of Lordly Caliber (USA) (Rev 1)'
    asks_for_paks = True        # After Start on the title it writes the table of files again
    start = AnyGame.start + AnyGame.play        # Before that, the screen is black between two scenes


class PuzzleLeague(AnyGame):
    file = 'Pokemon Puzzle League (USA)'


class Tetrisphere(AnyGame):
    file = 'Tetrisphere (USA)'


# The test can't do these, the panel can:
# - Ocarina of Time clears the upper 4 MB when it starts, and Rogue Squadron uses all of it, also the place of the code of the test.
# - 1080 crashes in the code of the test before the panel opens.
# - Paper Mario looks for a Rumble Pak, and Pokemon Snap reads the Controller Pak. The code presses nothing after either, there may be a pak with saves.
GAMES = {'sm64': Mario, 'dm': DrMario, 'hm': HarvestMoon, 'mm': MischiefMakers, 'ob': OgreBattle, 'ppl': PuzzleLeague, 'tet': Tetrisphere}


class Part:
    """Sessions: each starts with the console off and new contents in the memory of the SC64. The steps are those of the first one,
    because a game that goes on brings the rest with it. Runs: how often the game starts in the first session."""
    def __init__(self, about, sessions, runs, not_shown):
        self.about, self.sessions, self.runs, self.not_shown = about, sessions, runs, not_shown
        self.opens = sum(step[0] == 1 for _, steps in runs for step in steps)


def get_part(name, game):
    if name == '1':
        return Part('suspend, power off, go on, twice, then exit', 3,
                    [(0, [*game.start, choose(SUSPEND), *game.play, choose(CONTINUE), *game.play, choose(SUSPEND),
                          *game.play, choose(CONTINUE), wait(3), choose(EXIT)])],
                    'how the game sounds after it went on, and how the panel looks on the TV')
    if name == '3':
        times = 15 if game is Mario else 5
        return Part(f'{times} times open and continue, then exit', 1,
                    [(0, [*game.start, *([choose(CONTINUE), wait(1), press(0.1, START), wait(1), press(0.5, x=80)] * times), choose(EXIT)])],
                    'whether the sound cracks when the panel opens, and how the panel looks on the TV')
    if name == 'short':
        return Part('suspend, power off, go on, exit', 2, [(0, [*game.start, choose(SUSPEND), *game.play, choose(EXIT)])], 'what part 1 does not show')
    if name == '4' and not hasattr(game, 'save'):
        raise SystemExit('Nobody wrote down how this game saves')
    if name == '4':
        return Part('open during a save, exit, start again', 1, [(NEW_SAVE, [*game.save, *game.start, choose(EXIT)]), (0, [*game.start, choose(EXIT)])],
                    'letting go before the panel opens, and a save that the player makes in the middle of the game')
    raise SystemExit(f'No part {name}')


def make_plan(number, path, runs):
    """runs: flags and steps of each start of the game."""
    entries, steps = b'', []
    for flags, own_steps in runs:
        entries += struct.pack('>128sIII', path.encode(), flags, len(steps), len(own_steps))
        steps += own_steps
    if len(steps) > STEPS_MAX or len(runs) > RUNS_MAX:
        raise SystemExit('Too many steps')
    return (struct.pack('>IIIII', PLAN_MAGIC, VERSION, number, len(runs), len(steps)) + entries.ljust(140 * RUNS_MAX, b'\0') + b''.join(steps)).ljust(0x4000, b'\0')

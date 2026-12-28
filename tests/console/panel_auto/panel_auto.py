#!/usr/bin/env python3
"""panel_auto.py PART GAME OUT_DIR --menu sc64menu.n64 [--console | --card IMAGE]

Tests the in-game panel and suspending without a person at the controller, on a console over USB or in the emulator.
The menu is built with PANEL_AUTO=1. See .claude/skills/console-test. Ends with 0 only if every point passed.
"""
import argparse
import hashlib
import os
import random
import struct
import sys
import time

import evidence as ev
import plan
from consoles import Console, Emulator
from tamper import KINDS, tamper

FOLDER = '/Panel test/'
SCRUB_SEED = 0x50414E45
KEPT_STEP = 1       # src/menu/views/suspended.c
# How much sound a game has ahead when the panel opens again after 3 seconds, against the first time it opened. The controller may be read just
# before or just after the game adds a buffer, which makes a difference of nearly one. So it may be so many buffers more, or this part of the first.
SOUND_SECONDS, SOUND_MORE, SOUND_LEAST = 3, 0.75, 0.25
TICKS_PER_SECOND = 46875000
# Gaps in the sound per second after a game went on. In a few seconds up to 10 are fine: opening and leaving make one each, and Mischief
# Makers has some of its own, also before the first panel. A fault makes one in each frame, or nearly.
GAPS_LIMIT, GAPS_ALLOWED = 1, 10
# Between choosing Suspend and leaving, more are fine, but only up to so many ms for one and for all
LAST_GAP_MS, LAST_GAPS_MS = 5, 100
# A game may show nothing between two scenes. The code in the game then opens the panel again after a second, so often. See auto_ram.c.
LOOKS_MAX = 5
# SUSPEND_TRIES, PAK_QUIET_FRAMES and FAKE_TICKS in the code
SUSPEND_FRAMES, PAK_QUIET_FRAMES, PAK_WRITES_FRAMES = 180, 60, 50


# tests/console/cart_memory/main.c
NOTE, NOTE_MAGIC, ROUNDS_DONE = 0x3F0F000, 0x4D454D31, 99


def get_pattern(offset, number):
    value = (offset + number * 0x01000193) * 0x9E3779B1 & 0xFFFFFFFF
    return value ^ (value >> 15)


def make_cart_file(path, menu, number, plan_data):
    """The menu, and behind it nothing that a run before could have left: other bytes for each session."""
    with open(menu, 'rb') as f:
        data = bytearray(f.read())
    noise = random.Random(SCRUB_SEED ^ number).randbytes(0x10000)
    size = plan.CART_FILE_SIZE
    data += (noise * (size // len(noise) + 1))[:size - len(data)]
    data[plan.PLAN:plan.PLAN + len(plan_data)] = plan_data
    data[plan.STATUS:plan.STATUS + 64] = bytes(64)
    with open(path, 'wb') as f:
        f.write(data)
    return data


class Test:
    def __init__(self, options, console):
        self.options, self.console = options, console
        self.first_sound = None
        self.empty_looks = 0
        self.suspended = set()      # Sessions
        self.points = []
        self.state = None

    def check(self, name, faults):
        faults = [faults] if isinstance(faults, str) else list(faults or [])
        self.points.append((name, not faults))
        print(('PASS  ' if not faults else 'FAIL  ') + name + (': ' + '; '.join(faults[:6]) + (f' and {len(faults) - 6} more' if len(faults) > 6 else '') if faults else ''),
              flush=True)

    def save_picture(self, name, address, size, control, width):
        path = os.path.join(self.options.out, name + '.png')
        return ev.save_picture(path, self.console.read(address, size), control, width)

    def follow(self, evidence, limit):
        """Waits until the menu parks, a failure, or nothing happens any more."""
        limit *= self.console.slowness
        since, last_alive = time.monotonic(), None
        while time.monotonic() - since < limit:
            for note in evidence.read_new_notes():
                since = time.monotonic()
                print('      ' + str(note), flush=True)
                if note.what in (plan.OPENED, plan.WENT_ON) and note.a < 10:
                    name = f's{self.session}-{note.number:03}-' + ('opens' if note.what == plan.OPENED else 'is-back')
                    if not self.save_picture(name, plan.PICTURES + note.a * plan.PICTURE_SIZE, plan.PICTURE_SIZE, note.vi[0], note.vi[2] & 0xFFF):
                        self.black[note.number] = name
                if note.what in (plan.OPENED, plan.STARTS_GAME):
                    game = plan.GAMES[self.options.game]
                    self.saves[note.number] = self.console.read(game.save_address, game.save_size)
                if note.what in (plan.KEPT, plan.IDLE, plan.STUCK):
                    # 640 pixels of 16 bit, unless the menu ever changes that
                    self.save_picture(f's{self.session}-{note.number:03}-menu', plan.MENU_PICTURE, plan.MENU_PICTURE_SIZE, 2, 640)
                    return note
                if note.what in (plan.CANNOT_GO_ON, plan.GAVE_UP, plan.ASKED_PAK):
                    return note
            time.sleep(0.5)
        return None

    def check_pictures(self, name, notes):
        """An empty picture is only right if the N64 found it too in the memory that the TV gets, and a later look has a picture."""
        faults, waiting = [], []
        shown = [note for note in notes if note.what in (plan.OPENED, plan.WENT_ON)]
        self.empty_looks += sum(note.what == plan.OPENED and bool(note.b) for note in shown)
        for note in shown:
            black = self.black.get(note.number)
            if not black:
                waiting = []
            elif note.what != plan.OPENED or not note.b:
                faults.append(f'{black} is empty')
            else:
                waiting.append(black)
                if len(waiting) > LOOKS_MAX:
                    break
        if waiting:
            faults.append(f'empty, and no picture later: {", ".join(waiting)}')
        if not any(note.what == plan.OPENED for note in shown):
            faults.append('it never opened')
        self.check(name + 'the panel opens and shows a picture of the game', faults)

    def check_game(self, notes):
        """What every stay in a game has to show."""
        name = f'session {self.session}: '
        in_game = [note for note in notes if note.what >= 10]
        if not in_game:
            self.check(name + 'the code in the game runs', 'it wrote nothing')
            return
        self.check(name + 'nobody touched a controller',
                   [f'buttons {note.real_buttons | (note.b if note.what == plan.CLOSED else 0):X}' for note in in_game
                    if note.real_buttons or (note.what == plan.CLOSED and note.b)][:1])
        self.check(name + 'the game left the place of the test code alone', [f'{note.pattern} words changed' for note in in_game if note.pattern][:1])
        self.check(name + 'the game asks for no Controller Pak', [f'port {note.a}, command {note.b:08X}. There may be saves on it, so the test ends here'
                    for note in in_game if note.what == plan.ASKED_PAK])
        self.check(name + 'each step got what it waited for', [f'{note.missed & 0xFFFF} did not' + (', and the game asked for a Controller Pak' if note.missed >> 16 else '')
                    for note in in_game if note.missed][-1:])
        # Between two notes of the game itself
        slow = []
        for before, after in zip(in_game, in_game[1:]):
            if before.what in (plan.CLOSED, plan.WENT_ON) and after.what in (plan.OPENED, plan.REFUSED):
                reads = after.reads - before.reads
                if reads < 20 or after.pictures - before.pictures < reads // 8:
                    slow.append(f'{after.pictures - before.pictures} pictures in {reads} reads after note {before.number}')
                if after.silent - before.silent > max(5, reads // 10):
                    slow.append(f'no sound in {after.silent - before.silent} of {reads} reads after note {before.number}')
        self.check(name + 'the game draws and plays sound between the panels', slow)
        self.check_sound_ahead(name, in_game)

    def check_sound_ahead(self, name, in_game):
        """With less than before, the sound of a game has gaps. With more, it comes late."""
        opened = [note for note in in_game if note.what == plan.OPENED]
        self.first_sound = self.first_sound or (opened[0] if opened else None)
        # The clock of the game stands still from one note of an opening to the end of the panel
        others = [after for before, after in zip(opened, opened[1:]) if (after.ticks - before.ticks) % 2 ** 32 >= SOUND_SECONDS * TICKS_PER_SECOND]
        others += [after for before, after in zip(in_game, in_game[1:]) if before.what == plan.WENT_ON and after.what == plan.OPENED]
        if not others:
            return
        first, ahead = self.first_sound, [note.ahead for note in others]
        least, most = first.ahead * SOUND_LEAST, first.ahead + SOUND_MORE * max(note.buffer for note in (first, *others))
        print(f'      sound ahead: {first.ahead:.0f} bytes at first, then {min(ahead):.0f} to {max(ahead):.0f}, allowed {least:.0f} to {most:.0f}')
        self.check(name + 'the sound is as far ahead as at first', [f'{note.ahead:.0f} bytes at note {note.number}'
                   for note in others if not least <= note.ahead <= most])

    def check_gaps(self):
        faults = []
        for session in range(1, self.session + 1):
            stretches = self.console.get_gaps(session)
            for number, (seconds, gaps, lengths) in enumerate(stretches, 1):
                if session in self.suspended and number == len(stretches):
                    if max(lengths, default=0) > LAST_GAP_MS or sum(lengths) > LAST_GAPS_MS:
                        faults.append(f'{sum(lengths):.1f} ms, one of {max(lengths):.1f}, before the game was suspended, session {session}')
                        continue
                if gaps <= max(GAPS_ALLOWED, seconds * GAPS_LIMIT):
                    continue
                if session in self.suspended and number == len(stretches):
                    # Tetrisphere, with very little sound ahead, has one in each frame here.
                    print(f'NOTE: {len(lengths)} gaps in the sound, {sum(lengths):.1f} ms, before the game was suspended, session {session}')
                else:
                    faults.append(f'{gaps} in {seconds:.1f} s, session {session}, time {number}')
        self.check('no gaps in the sound after a game went on', faults)

    def go(self):
        options, part = self.options, plan.get_part(self.options.part, plan.GAMES[self.options.game])
        print(f'Part {options.part}, {options.game}: {part.about}. Menu {hashlib.sha256(open(options.menu, "rb").read()).hexdigest()}', flush=True)
        game = plan.GAMES[options.game]
        try:
            for self.session in range(1, part.sessions + 1):
                self.black, self.saves = {}, {}
                if not self.run_session(part, game):
                    self.check(f'session {self.session}: the test got to its end', 'it stopped before')
                    break
        finally:
            self.console.stop()
        if not options.console:
            self.check_gaps()
        used = self.console.get_settings_used()
        if used is not None:
            self.check('the counter of the play time in the SC64 is not touched', [f'{len(used)} commands, first: {used[0]}'] if used else [])
        paks = self.console.get_pak_faults(game.asks_for_paks)
        if paks is not None:
            self.check('the Controller Paks are as before', paks)
        return self.finish(part.not_shown)

    def test_memory(self):
        """cart_memory.z64 with AUTO=1. No menu, no game, no SD card."""
        console, options = self.console, self.options
        print(f'Part 5: does the memory of the SC64 survive restarts. {hashlib.sha256(open(options.menu, "rb").read()).hexdigest()}', flush=True)
        path, rounds, done = os.path.join(options.out, 'cart.bin'), [], False
        make_cart_file(path, options.menu, 1, b'')
        try:
            console.stop()
            console.start(path, from_card=False)
            console.switch_on()
            since = time.monotonic()
            while not done and time.monotonic() - since < 60 * console.slowness:
                magic, number, wrong, total = struct.unpack('>4I', console.read(NOTE, 16))
                if magic == NOTE_MAGIC and total == (magic + number + wrong) & 0xFFFFFFFF and number not in rounds:
                    rounds.append(number)
                    since, done = time.monotonic(), number == ROUNDS_DONE
                    print(f'      round {number}, {wrong} wrong words so far', flush=True)
                time.sleep(0.2)
            self.check('it restarted 5 times', [] if rounds == [1, 2, 3, 4, 5, ROUNDS_DONE] else f'rounds {rounds}')
            if done:
                self.check('the N64 found no wrong word', [] if not wrong else f'{wrong} wrong words')
                words = ev.get_words(console.read(plan.STATE, ev.STATE_SIZE))
                bad = [i * 4 for i, word in enumerate(words) if word != get_pattern(i * 4, 5)]
                self.check('the PC found no wrong word', [] if not bad else f'{len(bad)} from {bad[0]:X}')
        finally:
            console.stop()
            console.go_home()
        return self.finish('a suspended game, part 1 does')

    def finish(self, not_shown):
        passed = bool(self.points) and all(ok for _, ok in self.points)
        print(f'{"PASS" if passed else "FAIL"}: {sum(ok for _, ok in self.points)} of {len(self.points)} points. This does not show {not_shown}.')
        if self.empty_looks:
            print(f'NOTE: the panel opened on an empty picture {self.empty_looks} times, and the test looked again. If a game needs this in more than a few runs, look at it.')
        return passed

    def run_session(self, part, game):
        options, name, goes_on = self.options, f'session {self.session}: ', self.session > 1
        console = self.console
        number = random.SystemRandom().randrange(1, 2 ** 31)
        copies = 0 if options.console else plan.PAKS_ARE_COPIES
        path = os.path.join(options.out, 'cart.bin')
        contents = make_cart_file(path, options.menu, number, plan.make_plan(number, FOLDER + game.file + '.z64', [(flags | copies, steps) for flags, steps in ([(plan.MUST_GO_ON, [])] if goes_on else part.runs)]))
        console.stop()
        if goes_on and options.between:
            tamper(options.between, self)
        console.start(path)
        if isinstance(console, Console):
            # What was in there is gone, so the state can only come from the SD card
            left = console.read(plan.STATE, ev.STATE_SIZE)
            self.check(name + 'nothing of the state is left in the memory of the SC64', [] if left == contents[plan.STATE:plan.STATE + ev.STATE_SIZE] else 'other bytes than those of the PC')
        console.switch_on()
        evidence = ev.Evidence(console, number)
        last = self.follow(evidence, options.limit)
        notes = evidence.notes
        if last is None:
            self.check(name + 'it goes on', f'nothing new for {options.limit} s after: {notes[-1] if notes else "nothing at all"}')

        started = evidence.find(plan.MENU_STARTED)
        self.check(name + 'the menu knows of no failure', [f'failure {note.b}' for note in started if note.b and not note.a] if started else 'it never started')
        if goes_on:
            self.check_went_on(evidence, name)
        self.check_pictures(name, notes)
        self.check_game(notes)

        if self.session < part.sessions:
            return self.check_suspended(evidence, name, last)
        opened = sum(not note.b for note in evidence.find(plan.OPENED))     # Without those that came again
        if not goes_on:
            self.check(name + f'the panel opened {part.opens} times', [] if opened == part.opens else f'{opened} times')
        runs = 1 if goes_on else len(part.runs)
        self.check(name + 'exit leads to the menu', [] if last and last.what == plan.IDLE and len(started) == runs + 1 else f'last: {last}')
        if options.part == '4':
            self.check_save(evidence, name)
        return True

    def check_save(self, evidence, name):
        refused, opened, starts = (evidence.find(kind) for kind in (plan.REFUSED, plan.OPENED, plan.STARTS_GAME))
        self.check(name + 'the panel stays shut during the save, then opens',
                   [] if refused and opened and refused[0].number < opened[0].number else 'it was not refused before it opened')
        before, after = self.saves.get(opened[0].number if opened else 0), self.saves.get(starts[1].number if len(starts) > 1 else 0)
        if not before or not after:
            self.check(name + 'the save is still there after exit', 'it was not read')
            return
        self.check(name + 'the game wrote a save', 'it is empty' if len(set(before)) < 3 else [])
        self.check(name + 'the save is still there after exit', [] if before == after else f'{sum(a != b for a, b in zip(before, after))} bytes differ')

    def check_suspended(self, evidence, name, last):
        # Nothing may be half written on a Controller Pak
        least = PAK_QUIET_FRAMES + (PAK_WRITES_FRAMES if self.options.pak_writes else 0)
        self.check(name + f'the panel waits {least} frames before it takes the state',
                   [f'{SUSPEND_FRAMES - note.a} frames' for note in evidence.find(plan.SUSPENDS) if SUSPEND_FRAMES - note.a < least])
        self.suspended.add(self.session)
        stored = evidence.find(plan.SUSPENDED)
        self.check(name + 'the panel stores the state', [] if stored and not stored[-1].a else f'got to {stored[-1].b}' if stored else 'never')
        kept = last is not None and last.what == plan.KEPT
        self.check(name + 'the menu keeps the state on the SD card', [] if kept and last.a == KEPT_STEP and last.b == 0 else str(last))
        if not kept:
            return False
        # The menu overwrites the first word when the state is on the card
        self.state = ev.STATE_MAGIC + self.console.read(plan.STATE, ev.STATE_SIZE)[4:]
        with open(os.path.join(self.options.out, f's{self.session}.state'), 'wb') as f:
            f.write(self.state)
        faults = ev.check_state(self.state)
        self.check(name + 'the PC has a complete copy of the state', faults)
        return not faults

    def check_went_on(self, evidence, name):
        page, back = evidence.find(plan.PAGE), evidence.find(plan.WENT_ON)
        self.check(name + 'the page offers the place', [] if page and page[0].a & 2 else 'it does not')
        self.check(name + 'the game is back', [] if back else 'no')
        if not back:
            return
        self.check(name + 'all 8 MB are as the PC saw them before', ev.compare_memory(self.state, self.console.read(plan.SUMS, 66 * 8)))
        self.check(name + 'the registers are as the PC saw them before', ev.compare_registers(self.state, self.console.read(plan.REGISTERS, ev.HEADER_SIZE)))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('part')
    parser.add_argument('game', choices=plan.GAMES)
    parser.add_argument('out')
    parser.add_argument('--menu', required=True)
    parser.add_argument('--card', help='image for the emulator')
    parser.add_argument('--console', action='store_true')
    parser.add_argument('--paks', nargs='+', choices=['none', 'rumble', 'pak'], default=['none'], help='what is in each controller of the emulator, 1 to 4')
    parser.add_argument('--limit', type=int, default=100, help='seconds without any news before the test gives up')
    parser.add_argument('--pak-writes', action='store_true', help='the menu is built with AUTO_FAULT=3')
    parser.add_argument('--between', choices=KINDS, help='damage the state on the card of the emulator, to see that the test fails')
    options = parser.parse_args()
    os.makedirs(options.out, exist_ok=True)
    options.out, options.menu = os.path.abspath(options.out), os.path.abspath(options.menu)
    if options.console == bool(options.card):
        parser.error('either --console or --card')
    if options.console and options.between:
        parser.error('--between only works with --card')
    if options.console and options.part != '5' and plan.GAMES[options.game].asks_for_paks:
        parser.error('this game uses Controller Paks. There may be saves on the ones in the console.')
    if len(options.paks) > 4 or (options.console and options.paks != ['none']):
        parser.error('--paks is for the emulator, with up to 4 controllers')
    console = Console(options.out) if options.console else Emulator(options.out, options.menu, os.path.abspath(options.card), options.paks)
    test = Test(options, console)
    sys.exit(0 if (test.test_memory() if options.part == '5' else test.go()) else 1)


if __name__ == '__main__':
    main()

"""Damages the state on the SD card of the emulator between two sessions. The test has to fail each time."""
import os
import struct
import subprocess
import sys

import evidence as ev

FOLDER = '::/ptst/suspended'


def fix_checksums(state):
    struct.pack_into('>II', state, ev.BODY_SUM_OFFSET, *ev.checksum(state[ev.HEADER_SIZE:]))
    struct.pack_into('>II', state, ev.HEADER_SUM_OFFSET, *ev.checksum(state[:ev.HEADER_SUM_OFFSET]))


def change_byte(test, state):
    state[ev.MEMORY_OFFSET + 0x212345] ^= 1


def change_byte_and_checksums(test, state):
    change_byte(test, state)
    fix_checksums(state)


def change_register(test, state):
    """Only the PC can notice this one."""
    state[ev.LONG_OFFSET + 8 * 16 + 7] ^= 1
    fix_checksums(state)


def cut(test, state):
    del state[len(state) // 2:]


def use_older(test, state):
    """The one of the session before. It is complete, but another moment of the game."""
    if test.session == 2:
        test.older = bytes(state)
    else:
        state[:] = test.older


KINDS = {'byte': (change_byte, 2), 'fixed': (change_byte_and_checksums, 2), 'register': (change_register, 2), 'cut': (cut, 2), 'older': (use_older, 3)}


def tamper(kind, test):
    change, _ = KINDS[kind]
    if test.session > KINDS[kind][1]:
        return
    console, out = test.console, test.options.out
    card, path = os.path.join(out, f'card-{test.session}.img'), os.path.join(out, 'game.state')
    tool = os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../../tools/emulator/card_state.py')
    subprocess.run([sys.executable, tool, console.card, console.changes, card], check=True)
    names = subprocess.run(['mdir', '-b', '-i', card, FOLDER], check=True, stdout=subprocess.PIPE, text=True).stdout.split('\n')
    name = next(name for name in names if name.endswith('.state'))
    subprocess.run(['mcopy', '-n', '-o', '-i', card, name, path], check=True)
    with open(path, 'rb') as f:
        state = bytearray(f.read())
    before = bytes(state)
    change(test, state)
    if bytes(state) != before:
        print(f'      The state on the card is damaged: {kind}', flush=True)
    with open(path, 'wb') as f:
        f.write(state)
    subprocess.run(['mcopy', '-o', '-i', card, path, name], check=True)
    os.unlink(console.changes)
    console.card = card

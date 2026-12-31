#!/usr/bin/env python3
"""check_panel_transfers.py ELF: which controller transfers open the panel, and which ones let a game be suspended.

Runs the finished exception handler and the guard of src/suspend/resident/stub.S with the 64 bytes that games send to the controllers.
Each one also at the address that a console shows, which is 0x38 higher than in the emulator.
"""
import os
import re
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from check_handlers import Program   # noqa: E402

GAME, STUB_CODE = 0x80000120, 0x800001A8
BLOCK, SECOND = 0x200000, 46875000
HELD, NOT_HELD, OTHER_BUTTON, NOT_YET = '30100000', '00000000', '80000000', 'FFFFFFFF'
MODE_SUSPEND, MODE_CONTINUE, NO_TRIES_LEFT = 0x53555350, 0x434F4E54, 0xFFFFFFFF
SI_INTERRUPT, VI_INTERRUPT = 2, 8


def block(text):
    data = bytes.fromhex(text.replace(' ', ''))
    return data + bytes(64 - len(data))


def read(*answers, before='FF', missing='84'):
    """All ports. None is a port without a controller."""
    return block(''.join(before + (f'01{missing}01FFFFFFFF' if answer is None else f'010401{answer}') for answer in answers) + 'FE')


def ask(*types):
    return block(''.join('FF' + ('018300FFFFFF' if kind is None else f'010300{kind}') + 'FF' for kind in types) + 'FE')


def pak(port, command, address=0x0500, before='FF'):
    lengths = '2301' if command == 3 else '0321'
    return block('00' * port + before + f'{lengths}{command:02X}{address:04X}' + ('A5' * 32 + '00' if command == 3 else '00' * 33) + 'FE')


class Machine:
    """As much of the CPU as this code uses."""
    def __init__(self, program, data, console, count, mode=0, interrupt=SI_INTERRUPT, hold_start=0, damage=None,
                 tries=100, moments=0, chips=None):
        self.program, self.symbols = program, program.symbols
        self.memory, self.count, self.registers = {}, count, [0] * 32
        with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '../src/suspend/resident/layout.h'), encoding='utf8') as f:
            self.layout = {name: int(value, 0) for name, value in re.findall(r'#define (\w+)\s+(0x[0-9A-Fa-f]+|\d+)\b', f.read())}
        for i, value in enumerate(data):
            self.memory[BLOCK + i] = value
        self.chips = {0x04300008: interrupt, 0x0430000C: 0x3F, 0x04800000: BLOCK + (0x38 if console else 0), 0x04800018: 0, 0x04040010: 1,
                      0x0410000C: 0, 0x04600010: 0, 0x04600004: 0, 0x04600000: 0, **(chips or {})}
        self.set('hold_start', hold_start)
        self.set('suspend_mode', mode)
        self.set('suspend_tries', tries)
        self.set('suspend_moments', moments)
        if mode in (MODE_SUSPEND, MODE_CONTINUE):       # as in arm.c
            guard = self.symbols['guard'] + self.layout['GUARD_ARM_OFFSET']
            for i in (0, 12):
                self.store(program.word(guard + i), program.word(guard + i + 4), 4)
        if damage:          # the game wrote over this code
            self.set(damage, program.word(self.symbols[damage]) ^ 1)

    def set(self, symbol, value):
        self.store(self.symbols[symbol], value, 4)

    def get(self, symbol):
        return self.load(self.symbols[symbol], 4)

    def byte(self, address):
        physical = address & 0x1FFFFFFF
        if physical in self.memory:
            return self.memory[physical]
        if physical & ~3 in self.chips:
            return self.chips[physical & ~3] >> (24 - 8 * (physical & 3)) & 0xFF
        for copy, symbol, size in (('TRANSFER_COPY_ADDRESS', 'transfer', 0x90), ('WATCH_COPY_ADDRESS', 'watch', 0x70)):
            start = self.layout[copy]
            if start <= physical < start + size:
                physical += (self.symbols[symbol] & 0x1FFFFFFF) - start
                break
        if physical >= 0x13F00000:
            address = physical | 0xA0000000
        elif physical < 0x800000:
            address = physical | 0x80000000
        word = self.program.word(address & ~3)
        return 0 if word is None else word >> (24 - 8 * (address & 3)) & 0xFF

    def load(self, address, size):
        return int.from_bytes(bytes(self.byte(address + i) for i in range(size)), 'big')

    def store(self, address, value, size):
        for i in range(size):
            self.memory[(address & 0x1FFFFFFF) + i] = value >> (8 * (size - 1 - i)) & 0xFF

    def step(self, pc):
        """One instruction. Returns the address of a jump and whether what is behind it runs."""
        w, r = self.load(pc, 4), self.registers
        op, rs, rt, rd, function = w >> 26, w >> 21 & 31, w >> 16 & 31, w >> 11 & 31, w & 63
        low = w & 0xFFFF
        signed = (low ^ 0x8000) - 0x8000
        a, b, address = r[rs], r[rt], r[rs] + signed & 0xFFFFFFFF
        jump, runs_next = None, True
        if w == 0:
            pass
        elif op == 0 and function == 8:
            jump = a
        elif op == 2:
            jump = pc & 0xF0000000 | (w & 0x3FFFFFF) << 2
        elif op in (4, 5, 0x14, 0x15):
            if (a == b) != bool(op & 1):
                jump = pc + 4 + signed * 4 & 0xFFFFFFFF
            runs_next = jump is not None or op < 0x14
        elif op == 0:
            shift = w >> 6 & 31
            r[rd] = {0x00: b << shift, 0x02: b >> shift, 0x21: a + b, 0x23: a - b, 0x24: a & b, 0x25: a | b, 0x2B: int(a < b), 0x2D: a + b}[function] & 0xFFFFFFFF
        elif op in (9, 0x0C, 0x0D, 0x0E, 0x0F):
            r[rt] = {9: a + signed, 0x0C: a & low, 0x0D: a | low, 0x0E: a ^ low, 0x0F: low << 16}[op] & 0xFFFFFFFF
        elif op == 0x20:
            r[rt] = (self.load(address, 1) ^ 0x80) - 0x80 & 0xFFFFFFFF
        elif op == 0x22:
            count = 4 - (address & 3)
            r[rt] = self.load(address, count) << 8 * (4 - count) | b & (1 << 8 * (4 - count)) - 1
        elif op == 0x26:
            count = (address & 3) + 1
            r[rt] = b & ~((1 << 8 * count) - 1) & 0xFFFFFFFF | self.load(address & ~3, count)
        elif op in (0x23, 0x25):
            r[rt] = self.load(address, 4 if op == 0x23 else 2)
        elif op == 0x2B:
            self.store(address, b, 4)
        elif op in (0x37, 0x3F):        # ld and sd only keep registers of the game
            pass
        elif op == 0x10 and rs == 0:
            r[rt] = {9: self.count, 12: 0x0000FF01, 13: 0x00000400}[rd]
        elif not (op == 0x10 and rs == 4):
            raise ValueError(f'{pc:08X}: this test does not know {w:08X}')
        r[0] = 0
        return jump, runs_next

    def run(self):
        """Returns where it goes: game, or the program whose list it hands to transfer."""
        pc = STUB_CODE
        for _ in range(400000):
            if pc == GAME:
                return 'game'
            if pc == self.symbols['transfer']:
                return 'state' if self.registers[8] & 0x1FFFFFFF >= self.layout['STATE_CODE_CART_ADDRESS'] else 'panel'
            jump, runs_next = self.step(pc)
            if jump is None:
                pc += 4 if runs_next else 8
                continue
            again, _ = self.step(pc + 4)
            if again is not None:
                raise ValueError(f'{pc:08X}: a jump behind a jump')
            pc = jump
        raise ValueError('it never ends')


def main():
    program, faults, checks = Program(sys.argv[1]), [], 0
    start = 3 * SECOND

    def check(name, data, wanted, **options):
        nonlocal checks
        for console in (False, True):
            machine = Machine(program, data, console, **options)
            result = machine.run(), machine.get('hold_start')
            checks += 1
            if result != wanted:
                faults.append(f'{name}, {"console" if console else "emulator"}: {result[0]}, held since {result[1]}, not {wanted[0]}, {wanted[1]}')
            yield machine

    def press(name, data, held):
        """held: whether the buttons that open the panel are held on controller 1. None if the transfer says nothing about that."""
        first = {True: start, False: 0, None: 0}[held]
        list(check(name + ', first', data, ('game', first), count=start))
        kept = {True: 0, False: 0, None: start}[held]
        list(check(name + ', half a second later', data, ('panel' if held else 'game', kept), count=start + SECOND * 6 // 10, hold_start=start))
        if held:
            list(check(name + ', too early', data, ('game', start), count=start + SECOND // 10, hold_start=start))

    # Ogre Battle 64 always has all four ports in the transfer, with 1, 2 or 4 controllers. Pokemon Puzzle League has only two.
    for before, name in (('FF', 'libultra'), ('', 'without a byte before'), ('FFFFFFFFFF', 'five bytes before')):
        press(f'{name}, 1 controller', read(HELD, None, None, None, before=before), True)
        press(f'{name}, 2 controllers', read(HELD, NOT_HELD, None, None, before=before), True)
        press(f'{name}, 4 controllers', read(HELD, NOT_HELD, OTHER_BUTTON, NOT_HELD, before=before), True)
        press(f'{name}, two ports', read(HELD, NOT_HELD, before=before), True)
        press(f'{name}, only port 1', read(HELD, before=before), True)
        press(f'{name}, held on 2', read(NOT_HELD, HELD, None, None, before=before), False)
        press(f'{name}, held on 2 to 4, another one on 1', read(OTHER_BUTTON, HELD, HELD, HELD, before=before), False)
        press(f'{name}, controller 1 pulled out', read(None, HELD, None, None, before=before), None)
        press(f'{name}, no answer in time', read(None, HELD, before=before, missing='44'), None)
        press(f'{name}, not sent yet', read(NOT_YET, NOT_YET, NOT_YET, NOT_YET, before=before), None)
    press('only port 2', block('00 FF010401' + HELD + 'FE'), None)
    press('only port 2, without a byte before', block('00 010401' + HELD + 'FE'), None)
    press('ports 2 and 4', block('00 FF010401' + HELD + '00 FF010401' + HELD + 'FE'), None)
    press('port 1 is asked, port 2 is read', block('FF010300050001FF FF010401' + HELD + 'FE'), None)
    press('what is connected', ask('050001', '050002', None, None), None)
    press('what is connected, as Pokemon Puzzle League asks', block('FF0103FFFFFFFFFF FF0103FFFFFFFFFF FE'), None)
    press('reset of all ports, as Pokemon Puzzle League does it', block('FDFDFDFD FE0002FF FF010300050002FF FE'), None)
    press('what is in the cartridge, as Super Mario 64 asks', block('00000000 FF010300FFFFFFFF FE'), None)
    press('EEPROM of Super Mario 64, read', block('00000000 020804 00' + '00' * 8 + 'FE' + '0000FF00' * 11), None)
    press('EEPROM of Super Mario 64, write', block('00000000 0A0105 38' + 'FF' * 8 + 'FE0000' + 'FF000000' * 11), None)
    press('EEPROM', block('00000000 FF020804' + '00' * 9 + 'FE'), None)
    for port in range(4):
        for command in (2, 3):
            press(f'pak in port {port + 1}, command {command}', pak(port, command), None)

    # Suspending: the last transfer has to be one that rcp_load can send again
    def suspend(name, data, possible):
        for machine in check(name + ', suspend', data, ('state' if possible else 'game', 0), count=start, mode=MODE_SUSPEND, interrupt=VI_INTERRUPT):
            pass

    for before in ('FF', '', 'FFFFFFFFFF'):
        suspend('4 controllers', read(NOT_HELD, NOT_HELD, NOT_HELD, NOT_HELD, before=before), True)
        suspend('controller 1 pulled out', read(None, NOT_HELD, before=before), True)
    suspend('what is connected, two ports', block('FF0103FFFFFFFFFF FF0103FFFFFFFFFF FE'), False)
    suspend('reset of all ports', block('FDFDFDFD FE0002FF FF010300050002FF FE'), False)
    suspend('what is connected', ask('050001', None, None, None), True)
    for port in range(4):
        for command in (2, 3):
            suspend(f'pak in port {port + 1}, command {command}', pak(port, command), False)

    # A command after the full sync leaves the RDP busy, as in 1080. Any other list may not be finished.
    full, pipe, other = 0xE9000000, 0xE7000000, 0xFA000000
    for name, status, end, current, commands, possible in (
            ('a pipe sync after the full sync', 0x40, 0x2000, 0x2000, (full, pipe), True), ('the same in DMEM', 0x41, 0x800, 0x800, (full, pipe), True),
            ('the same, still drawing', 0x60, 0x2000, 0x2000, (full, pipe), False), ('the same, still reading', 0x140, 0x2000, 0x2000, (full, pipe), False),
            ('the same, not read to the end', 0x40, 0x2000, 0x1FF8, (full, pipe), False), ('no full sync', 0x40, 0x2000, 0x2000, (other, pipe), False),
            ('another command after the full sync', 0x40, 0x2000, 0x2000, (full, other), False), ('a very short list', 0x40, 8, 8, (full, pipe), False)):
        at = end + (0x04000000 if status & 1 else 0)
        chips = {0x0410000C: status, 0x04100004: end, 0x04100008: current, at - 16: commands[0], at - 8: commands[1]}
        list(check(f'suspend, {name}', read(NOT_HELD), ('state' if possible else 'game', 0), count=start, mode=MODE_SUSPEND, interrupt=VI_INTERRUPT, chips=chips))
        if status == 0x40 and possible:
            list(check(f'panel, {name}', read(HELD), ('panel', 0), count=start + SECOND * 6 // 10, hold_start=start, chips=chips))

    # Neither program may start through code that the game wrote over. Without a way back to the game, the panel stays shut.
    for damage in ('transfer', 'resume'):
        list(check(f'{damage} is damaged', read(HELD), ('game', 0), count=start + SECOND * 6 // 10, hold_start=start, damage=damage))
    list(check('transfer is damaged, suspend', read(NOT_HELD), ('game', 0), count=start, mode=MODE_SUSPEND, interrupt=VI_INTERRUPT, damage='transfer'))

    # A game may keep something of its own where the three words are. Not a byte of it may change.
    words = 'suspend_mode', 'suspend_tries', 'suspend_moments'
    for own in ((1, 0, 0), (1, 1, 1), (0x80, 5, 0), (0xFFFFFFFF, 0, 7), (0x53555351, 0, 0), (0x434F0000, 100, 60)):
        for damage in (None, 'transfer'):
            for interrupt in (SI_INTERRUPT, SI_INTERRUPT | VI_INTERRUPT):
                for machine in check(f'the game has {own[0]:X}, {own[1]:X}, {own[2]:X} there', read(HELD), ('game', 0), count=start + SECOND * 6 // 10, hold_start=start,
                                     mode=own[0], tries=own[1], moments=own[2], damage=damage, interrupt=interrupt):
                    left = tuple(machine.get(word) for word in words)
                    if left != own:
                        faults.append(f'the game had {own} there, and now {left}')

    # Without a clean moment there is only a message, but it needs the same memory. The graphics chips may still use that.
    busy = {'RSP': {0x04040010: 0}, 'RDP': {0x0410000C: 0x60}, 'RDP, which reads commands,': {0x0410000C: 0x100}}
    for mode in (MODE_SUSPEND, MODE_CONTINUE):
        for interrupt in (SI_INTERRUPT, VI_INTERRUPT):
            for name, chips in (('nothing', None), *busy.items()):
                for machine in check(f'gives up, {name} is busy', read(NOT_HELD), ('game' if chips else 'state', 0), count=start, mode=mode, tries=0,
                                     interrupt=interrupt, chips=chips):
                    tries = machine.get('suspend_tries')
                    if (tries != NO_TRIES_LEFT) if not chips else not 0 < tries <= 100:
                        faults.append(f'gives up, {name} is busy: {tries:X} tries are left')
    for name, chips in busy.items():
        list(check(f'panel, {name} is busy', read(HELD), ('game', start + SECOND // 10 * 6 - 0x01650000), count=start + SECOND // 10 * 6, hold_start=start, chips=chips))

    # A write to the memory of a pak starts the count of frames again, and nothing else does
    def count_again(name, data, again):
        for machine in check(name + ', count', data, ('game', 0), count=start, mode=MODE_SUSPEND):
            if (machine.get('suspend_moments') != 0) != again:
                faults.append(f'{name}: the frames are {"not " if again else ""}counted again')

    for before in ('FF', '', 'FFFF'):
        for port in range(4):
            count_again(f'write to port {port + 1}', pak(port, 3, before=before), True)
            count_again(f'rumble in port {port + 1}', pak(port, 3, 0xC000, before=before), False)
            count_again(f'read of port {port + 1}', pak(port, 2, before=before), False)
    count_again('buttons', read(HELD, NOT_HELD, None, None), False)

    print(f'{sys.argv[1]}: {checks} controller transfers, {len(faults)} faults')
    for fault in faults:
        print('  ' + fault)
    sys.exit(1 if faults else 0)


if __name__ == '__main__':
    main()

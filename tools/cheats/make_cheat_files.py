#!/usr/bin/env python3
"""make_cheat_files.py CARD DATABASE OUT [--checked FILE] [--report FILE]

Writes a cheat file for every ROM of CARD that the cheat files of Project64 (DATABASE, its folder Config/Cheats) know by
check code, so with codes for that version only. If there are few, and the old file next to the ROM has the same addresses,
its other cheats are kept. OUT gets the folders of the card. --checked is what check_in_game.py
found out: cheats to leave out, and cheats of the old files that belong to a ROM no database knows.
"""
import argparse
import collections
import json
import os

import project64
from cheat_codes import Cheat, problem, read_list, read_note, write_list
from cheat_names import correct_name
from old_lists import new_ones, same_version

ROMS = ('.z64', '.n64', '.v64')


def header(path):
    with open(path, 'rb') as f:
        data = bytearray(f.read(0x40))
    if data[0] == 0x37:
        data[0::2], data[1::2] = data[1::2], data[0::2]
    elif data[0] == 0x40:
        data = bytearray(b''.join(data[i:i + 4][::-1] for i in range(0, 0x40, 4)))
    return bytes(data)


def roms(card):
    for folder, _, names in sorted(os.walk(card)):
        for name in sorted(names):
            if name.lower().endswith(ROMS):
                data = header(os.path.join(folder, name))
                yield os.path.relpath(os.path.join(folder, name), card), data[0x10:0x18].hex().upper(), data[0x3B:0x3F].decode('ascii', 'replace')


def clean(cheats, game_code, why):
    """Leaves out what can't work and what is there twice. No two cheats keep the same name."""
    out, seen = [], set()
    for cheat in cheats:
        cheat.codes = [(a, v) for a, v in cheat.codes if a >> 24 not in (0xCC, 0xDE, 0xEE, 0xFF, 0x20)]
        reason = problem(cheat, game_code) if cheat.codes else 'incomplete'
        if not reason and cheat.key() in seen:
            reason = 'twice'
        if reason:
            why[reason] += 1
            continue
        seen.add(cheat.key())
        out.append(cheat)
    names = collections.Counter(cheat.name.lower() for cheat in out)
    number = collections.Counter()
    for cheat in out:
        key = cheat.name.lower()
        if names[key] > 1:
            number[key] += 1
            if number[key] > 1:
                cheat.name += f' ({number[key]})'
                why['numbered'] += 1
    return out


def check_correction(wrong, right, left_out, cheats):
    """What corrections.txt says about a game and does nothing, or nothing new. LEFT_OUT and CHEATS: what it took out, what stayed."""
    taken, kept = {cheat.key() for cheat in left_out}, {cheat.key() for cheat in cheats}
    for address in sorted(wrong - {project64.ANY} - {cheat.codes[0][0] for cheat in left_out}):
        yield f'no cheat starts with {address:08X}'
    for entry in right:
        for cheat in entry.cheats():
            if cheat.key() not in kept:
                yield f'can\'t use the correction "{entry.path}"'
            elif (cheat.key() in taken) != entry.again:
                yield f'"{entry.path}" ' + ('is new, take away "again"' if entry.again else 'is the same as a cheat left out above. If it has to stay, write "again" before it')


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('card')
    parser.add_argument('database')
    parser.add_argument('out')
    parser.add_argument('--checked')
    parser.add_argument('--corrections', default=project64.CORRECTIONS)
    parser.add_argument('--report')
    options = parser.parse_args()

    if os.path.realpath(options.out) == os.path.realpath(options.card):
        parser.error('OUT must be another folder than CARD, the old cheat files are still needed')
    left_out = {}
    known = project64.read(options.database, left_out, options.corrections)
    corrections, notes = project64.read_corrections(options.corrections), project64.read_notes(options.corrections)
    checked = {}
    if options.checked:
        with open(options.checked, encoding='utf-8') as f:
            checked = json.load(f)
    report, why, kinds = [], collections.Counter(), collections.Counter()
    for rom, check_code, game_code in roms(options.card):
        name = os.path.splitext(rom)[0] + '.datel.txt'
        old, note = [], ''
        if os.path.exists(os.path.join(options.card, name)):
            with open(os.path.join(options.card, name), encoding='utf-8', errors='replace') as f:
                text = f.read()
            old, note = read_list(text), read_note(text)
        found = checked.get(check_code, {})
        source, cheats = '', []
        if check_code in known:
            source = known[check_code][0]
            cheats, _ = project64.convert(known[check_code][1])
        cheats += same_version(cheats, old)
        cheats += new_ones(cheats, [Cheat(c['name'], [tuple(code) for code in c['codes']]) for c in found.get('add', [])])
        bad = {tuple(map(tuple, codes)) for codes in found.get('leave_out', [])}
        why['does not run in the game'] += sum(c.key() in bad for c in cheats)
        wrong, right = corrections.get(check_code, (set(), []))
        stays = {c.key() for entry in right for c in entry.cheats()}
        out = [c for c in cheats if c.codes and (c.codes[0][0] in wrong or project64.ANY in wrong) and c.key() not in stays]
        for cheat in cheats:
            cheat.name = correct_name(cheat.name, os.path.basename(rom))
        cheats = clean([c for c in cheats if c.key() not in bad and c not in out], game_code, why)
        out += [c for entry in left_out.get(check_code, []) for c in entry.cheats() or []]
        for message in check_correction(wrong, right, out, cheats):
            print(f'corrections.txt, {rom}: {message}')
        report.append((os.path.splitext(rom)[0].replace(os.sep, '/'), check_code, len(old), len(cheats), source or ('tested in the emulator' if cheats else '')))
        if not cheats:
            continue
        for cheat in cheats:
            kinds.update({address >> 24 for address, _ in cheat.codes})
        path = os.path.join(options.out, name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'w', encoding='utf-8', newline='\n') as f:
            f.write(write_list(cheats, notes.get(check_code, note)))

    if options.report:
        with open(options.report, 'w', encoding='utf-8', newline='\n') as f:
            f.write('ROM\tcheck code\tbefore\tafter\tsource\n')
            f.writelines('\t'.join(map(str, row)) + '\n' for row in report)
    print(sum(1 for r in report if r[3]), 'files,', sum(r[3] for r in report), 'cheats, before', sum(1 for r in report if r[2]), 'files,', sum(r[2] for r in report))
    print('left out:', dict(why))
    print('cheats with each type:', {f'{k:02X}': n for k, n in sorted(kinds.items())})


if __name__ == '__main__':
    main()

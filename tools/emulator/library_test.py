#!/usr/bin/env python3
"""library_test.py MENU_ROM OUT_DIR CARD_FOLDER [-j JOBS] [-m TEXT] [--mods MODS_JSON]

Starts every ROM of a card through the menu, one emulator run each. Checks that the cartridge memory holds the
game byte for byte, that the game keeps drawing, and that the picture is not empty. With --mods it starts each
mod instead. With --clips it also records two clips of each game (160x120, 15 per second, RGB, gzip) for previews: one
without any button pressed, one after pressing Start. Results go to OUT_DIR/results.jsonl. Run it again to continue.
The card is only read.
"""
import argparse
import concurrent.futures
import gzip
import json
import os
import shutil
import subprocess
import threading
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
GAMES = ('.z64', '.n64', '.v64')
RUN = ['wait 150', 'press B 4 20', 'press A 4 40', 'press A 4 90', 'shot page', 'mark launch', 'press A 4 1',
       'wait 700', 'mark play', 'wait 500', 'shot t1', 'press START 4 60', 'press START 4 300', 'shot t2', 'wait 400', 'shot t3', 'quit']
CLIP_FRAMES = 120
SDRAM_SIZE = 64 * 1024 * 1024 - 128 * 1024    # The SC64 has the rest of a large game in flash memory, which is not in the dump
lock = threading.Lock()


def clip_steps(name):
    return [step for i in range(CLIP_FRAMES) for step in (f'shot {name}{i:03d}', 'wait 3')]


def run_steps(clips):
    if not clips:
        return RUN
    i, j = RUN.index('shot t1'), RUN.index('shot t3')
    return RUN[:i] + ['wait 700'] + clip_steps('demo') + RUN[i:j] + clip_steps('game') + RUN[j:]


def small(path):
    """A screenshot as 160x120 RGB. Averages blocks of pixels, or repeats them for a smaller picture."""
    with open(path, 'rb') as f:
        width, height = map(int, f.readline().split()[1:3])
        data = f.read()
    if len(data) < width * height * 3:
        return bytes(160 * 120 * 3)
    out = bytearray()
    for y in range(120):
        y0 = y * height // 120
        row, below = (data[min(line, height - 1) * width * 3:][:width * 3] for line in (y0, y0 + 1))
        for x in range(160):
            a = x * width // 160
            b = min(a + 1, width - 1)
            for c in range(3):
                out.append((row[a * 3 + c] + row[b * 3 + c] + below[a * 3 + c] + below[b * 3 + c]) >> 2)
    return bytes(out)


def save_clip(folder, name, output):
    frames = [os.path.join(folder, f'{name}{i:03d}.ppm') for i in range(CLIP_FRAMES)]
    if all(map(os.path.exists, frames)):
        with gzip.open(output, 'wb', 5) as f:
            for frame in frames:
                f.write(small(frame))


def big_endian(data):
    if data[:4] == b'\x37\x80\x40\x12':
        data = bytearray(data)
        data[0::2], data[1::2] = data[1::2], data[0::2]
    return bytes(data)


def colors(path):
    """How many different colors a screenshot has."""
    with open(path, 'rb') as f:
        f.readline()
        data = f.read()
    return len({data[i:i + 3] for i in range(0, len(data) - 2, 3)})


def make_card(image, rom, extra):
    """A card with one game in the folder A, so that the same key presses start any game."""
    size = max(300, sum(os.path.getsize(p) for p in [rom, *(source for source, _ in extra)]) // 2 ** 20 + 100)
    subprocess.run(['truncate', '-s', f'{size}M', image], check=True)
    subprocess.run(['mkfs.vfat', '-F', '32', '-s', '8', image], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    subprocess.run(['mmd', '-i', image, '::/A', '::/menu'], check=True)
    subprocess.run(['mcopy', '-i', image, rom, '::/A/game' + os.path.splitext(rom)[1].lower()], check=True)
    for source, target in extra:
        parts = target.split('/')[:-1]
        for i in range(1, len(parts) + 1):
            subprocess.run(['mmd', '-D', 's', '-i', image, '::/' + '/'.join(parts[:i])], stderr=subprocess.DEVNULL)
        subprocess.run(['mcopy', '-o', '-i', image, source, '::/' + target], check=True)


def apply_ips(rom, patch):
    out, p = bytearray(rom), 5
    wide = patch[:5] == b'IPS32'
    n, end = (4, b'EEOF') if wide else (3, b'EOF')
    while patch[p:p + n] != end:
        offset, size = int.from_bytes(patch[p:p + n], 'big'), int.from_bytes(patch[p + n:p + n + 2], 'big')
        p += n + 2
        if size:
            data, p = patch[p:p + size], p + size
        else:
            data, p = patch[p + 2:p + 3] * int.from_bytes(patch[p:p + 2], 'big'), p + 3
        out.extend(bytes(max(0, offset + len(data) - len(out))))
        out[offset:offset + len(data)] = data
    return bytes(out)


def test(name, rom, mod, options):
    folder = os.path.join(options.work or options.out, 'run-' + name)
    shutil.rmtree(folder, ignore_errors=True)
    os.makedirs(folder)
    image, script = os.path.join(folder, 'card.img'), os.path.join(folder, 'keys.txt')
    result = {'name': name, 'rom': rom, 'mod': mod and mod['name']}
    try:
        with open(rom, 'rb') as f:
            expected = big_endian(f.read())
        extra = []
        if mod:
            with open(mod['file'], 'rb') as f:
                data = f.read()
            expected = apply_ips(expected, data) if mod['file'].endswith('.ips') else data
            settings = os.path.join(folder, 'game.ini')
            with open(settings, 'w') as f:
                f.write(f"mod={mod['name']}\n")
            extra = [(mod['file'], f"menu/mods/{mod['check_code'].upper()}/{os.path.basename(mod['file'])}"), (settings, 'A/game.ini')]
        expected = expected[:SDRAM_SIZE]
        make_card(image, rom, extra)
        with open(script, 'w') as f:
            f.write('\n'.join(run_steps(options.clips)))
        environment = dict(os.environ, RIG_TIMEOUT='1500', RIG_RENDER_THREADS='2', RIG_NO_PNG='1')
        subprocess.run(['bash', os.path.join(HERE, 'run.sh'), options.menu, image, script, folder, 'RIG_DUMP_CART=1'],
                       env=environment, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        with open(os.path.join(folder, 'events.log'), errors='replace') as f:
            result['segments'] = [line.split('|')[0].strip()[:90] for line in f if line.startswith('SEG')]
        dump = os.path.join(folder, 'cart.bin')
        if os.path.exists(dump):
            with open(dump, 'rb') as f:
                loaded = f.read(len(expected))
            result['same'] = loaded == expected
            if not result['same']:
                result['different'] = [hex(i) for i in range(0, len(expected), 4096) if loaded[i:i + 4096] != expected[i:i + 4096]][:8]
        else:
            result['error'] = 'the emulator stopped'
        result['colors'] = [colors(p) if os.path.exists(p) else 0 for p in (os.path.join(folder, f't{i}.ppm') for i in (1, 2, 3))]
        shots = [path for path in (os.path.join(folder, shot + '.ppm') for shot in ('page', 't1', 't2', 't3')) if os.path.exists(path)]
        subprocess.run(['python3', os.path.join(HERE, 'ppm_to_png.py'), *shots], check=True)
        for path in shots:
            shot = os.path.splitext(os.path.basename(path))[0]
            shutil.copyfile(path[:-3] + 'png', os.path.join(options.out, 'shots', f'{name}-{shot}.png'))
        if options.clips:
            for clip in ('demo', 'game'):
                save_clip(folder, clip, os.path.join(options.out, 'clips', f'{name}-{clip}.rgb.gz'))
    except (OSError, subprocess.CalledProcessError, IndexError, ValueError) as e:
        result['error'] = str(e)
    shutil.rmtree(folder, ignore_errors=True)
    result['ok'] = result.get('same', False) and max(result.get('colors', [0])) > 8
    with lock:
        with open(os.path.join(options.out, 'results.jsonl'), 'a') as f:
            f.write(json.dumps(result) + '\n')
        print('ok ' if result['ok'] else 'BAD', name, os.path.basename(rom), result['mod'] or '', result.get('error', ''), result.get('colors'), flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('menu')
    parser.add_argument('out')
    parser.add_argument('card')
    parser.add_argument('-j', '--jobs', type=int, default=4)
    parser.add_argument('-m', '--match', default='')
    parser.add_argument('--mods')
    parser.add_argument('--clips', action='store_true')
    parser.add_argument('--work', help='folder for temporary files')
    options = parser.parse_args()
    options.menu, options.out = os.path.abspath(options.menu), os.path.abspath(options.out)
    for name in ('shots', 'clips'):
        os.makedirs(os.path.join(options.out, name), exist_ok=True)

    jobs = []
    if options.mods:
        with open(options.mods) as f:
            jobs = [(f'mod{i:04d}', mod['rom_path'], mod) for i, mod in enumerate(json.load(f))]
    else:
        roms = [os.path.join(folder, name) for folder, _, names in os.walk(options.card) for name in names
                if name.lower().endswith(GAMES) and os.path.relpath(folder, options.card).split(os.sep)[0] not in ('.', 'menu')]
        # Named after the path, so that games can be added in between.
        jobs = [(f'{zlib.crc32(os.path.relpath(rom, options.card).encode()):08x}', rom, None) for rom in sorted(roms)]
    done = set()
    if os.path.exists(os.path.join(options.out, 'results.jsonl')):
        with open(os.path.join(options.out, 'results.jsonl')) as f:
            done = {json.loads(line)['name'] for line in f}
    jobs = [job for job in jobs if job[0] not in done and options.match.lower() in job[1].lower()]
    with concurrent.futures.ThreadPoolExecutor(options.jobs) as pool:
        for future in [pool.submit(test, *job, options) for job in jobs]:
            future.result()


if __name__ == '__main__':
    main()

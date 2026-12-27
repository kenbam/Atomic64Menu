#!/usr/bin/env python3
"""make_pictures.py MENU_ROM CARD_IMAGE [NAME...]: makes the pictures and clips in docs/images. Run it in WSL.

Each file in scripts/ is a run of the emulator rig (see tools/emulator). "shot NAME" becomes NAME.webp, and what is between
"record NAME" and the next "record" becomes a clip that repeats. The number after NAME is how many fields apart
the pictures are. It has to be even, because the odd and even fields of an interlaced picture differ. After it:
    hold 1          keeps the last picture for a second
    first 60        starts at 60 percent of the clip, for browsers that show only the first picture
    from 4 to 10    keeps these seconds
    fade 12         fades the last 12 pictures into the first ones, so that the clip repeats without a jump
    quality 60      larger and sharper than 40
    whole 8         stores every eighth picture in full, against leftovers of the pictures before it. Otherwise every 45th is.
    steady 1        is for edges that differ a little in each of the three framebuffers, which makes a file large
Lines that start with "#! " are settings for config.ini, in [menu] or with a section as in
"#! menu_beta_flag.background_visualizer_enabled=1". "#sheet NAME 3 One Two_words" puts the shots one, two_words and so on into one
picture, 3 in a row, with their names. "#players Alice Tom" is a run with these players. The history on the card belongs to the first.
CARD_IMAGE is from make_card.py. The menu needs FLAGS=-DFEATURE_PERF_TRACE. With NAMEs, only these scripts run.
"setup" only runs by name, with an image of a card with a few games that comes fresh from tools/setup_card.py.
"""
import glob
import os
import re
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
IMAGES = os.environ.get('PICTURES_OUT', f'{HERE}/../../docs/images')
FONT = f'{HERE}/../../assets/fonts/Firple-Bold.ttf'
WIDTH, HEIGHT = 640, 474
CROP = f'crop={WIDTH}:{HEIGHT}:0:0'       # The last lines of a picture are memory that is not on the screen
FIELDS_PER_SECOND = 60000 / 1001


def picture_size(path):
    with open(path, 'rb') as f:
        return f.readline().split()[1:3]


def prepare_clip(run, name, every, options):
    """A game that starts has another resolution or a black screen. The clip ends before that. Returns the pattern of the frames."""
    frames = sorted(glob.glob(f'{run}/{name}-[0-9]*.ppm'))
    seconds = every / FIELDS_PER_SECOND
    frames = frames[int(int(options.get('from', 0)) / seconds):int(int(options['to']) / seconds) if 'to' in options else None]
    for i, path in enumerate(frames):
        with open(path, 'rb') as f:
            black = not any(f.read()[100000:-20000:7])
        if picture_size(path) != picture_size(frames[0]) or black:
            for rest in frames[i:]:
                os.remove(rest)
            frames = frames[:i]
            break
    fade = int(options.get('fade', 0))
    for i in range(fade):
        subprocess.run(['convert', frames[i - fade], frames[i], '-compose', 'blend', '-define', f'compose:args={100 * (i + 1) // (fade + 1)}',
                        '-composite', f'{run}/fade-{name}-{i:04}.ppm'], check=True)
    if fade:
        frames = frames[fade:-fade] + [f'{run}/fade-{name}-{i:04}.ppm' for i in range(fade)]
    frames += frames[-1:] * int(int(options.get('hold', 0)) * FIELDS_PER_SECOND / every)
    start = len(frames) * int(options.get('first', 0)) // 100
    for i, path in enumerate(frames[start:] + frames[:start]):
        os.link(path, f'{run}/clip-{name}-{i:04}.ppm')
    return f'{run}/clip-{name}-%04d.ppm'


def make_sheet(run, name, columns, titles):
    for i, title in enumerate(titles):
        text = f"drawtext=fontfile={FONT}:text='{title.replace('_', ' ')}':fontcolor=white:fontsize=18:x=(w-text_w)/2:y=230"
        subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', f'{run}/{title.lower()}.ppm', '-vf', f'{CROP},scale=300:222:flags=area,pad=308:256:4:4,{text}',
                        f'{run}/tile-{name}-{i:02}.png'], check=True)
    subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', f'{run}/tile-{name}-%02d.png', '-vf', f'tile={columns}x{-(-len(titles) // columns)}',
                    '-frames:v', '1', '-c:v', 'libwebp', '-quality', '85', f'{IMAGES}/{name}.webp'], check=True)


def split_webp(data):
    """Returns the chunks as [(name, content)]."""
    chunks, at = [], 12
    while at + 8 <= len(data):
        size = int.from_bytes(data[at + 4:at + 8], 'little')
        chunks.append((data[at:at + 4], data[at + 8:at + 8 + size]))
        at += 8 + size + size % 2
    return chunks


def get_time(frame):
    """In milliseconds."""
    return int.from_bytes(frame[12:15], 'little')


def encode(pattern, rate, options, path):
    """The encoder leaves out small differences to the last picture, and they add up. So a whole picture comes once in a while.
    It also drops pictures that don't change at the end, so the last one gets their time."""
    count, length = len(glob.glob(re.sub(r'%\d+d', '*', pattern))), int(options.get('whole', 45))
    # 0x12: animated, and with transparent pixels, which is how the encoder marks what doesn't change.
    size = (WIDTH - 1).to_bytes(3, 'little') + (HEIGHT - 1).to_bytes(3, 'little')
    chunks, passed = [(b'VP8X', b'\x12\0\0\0' + size), (b'ANIM', bytes(6))], 0
    for start in range(0, count, length):
        part = f'{os.path.dirname(pattern)}/part.webp'
        subprocess.run(['ffmpeg', '-v', 'error', '-y', '-framerate', str(rate), '-i', pattern, '-vf', f'trim=start_frame={start}:end_frame={start + length},setpts=PTS-STARTPTS',
                        '-c:v', 'libwebp_anim', '-lossless', '0', '-quality', options.get('quality', '40'), '-compression_level', '6', '-loop', '0', part], check=True)
        with open(part, 'rb') as f:
            made = split_webp(f.read())
        frames = [content for name, content in made if name == b'ANMF']
        if not frames:      # Nothing moves in this part
            still = next(content for name, content in made if name == b'VP8 ')
            frames = [bytes(6) + size + bytes(4) + b'VP8 ' + len(still).to_bytes(4, 'little') + still + b'\0' * (len(still) % 2)]
        end = round(min(start + length, count) * 1000 / rate)
        time = end - passed - sum(get_time(frame) for frame in frames[:-1])
        frames[-1] = frames[-1][:12] + time.to_bytes(3, 'little') + frames[-1][15:]
        chunks += [(b'ANMF', frame) for frame in frames]
        passed = end
    body = b'WEBP' + b''.join(name + len(content).to_bytes(4, 'little') + content + b'\0' * (len(content) % 2) for name, content in chunks)
    with open(path, 'wb') as f:
        f.write(b'RIFF' + len(body).to_bytes(4, 'little') + body)


def check_clip(path, pattern):
    """Prints how far the finished clip is from what was recorded, in the worst 8x8 pixels of all pictures. One picture too early or late is fine."""
    run = os.path.dirname(pattern)
    with open(path, 'rb') as f:
        times = [get_time(content) for name, content in split_webp(f.read()) if name == b'ANMF']
    subprocess.run(['convert', path, '-coalesce', '-depth', '8', f'{run}/seen-%04d.ppm'], check=True)
    meant = sorted(glob.glob(re.sub(r'%\d+d', '*', pattern)))
    worst, passed, total = (0, 0), 0, sum(times)
    for i, time in enumerate(times):
        at = round(passed * len(meant) / total)
        results = [subprocess.run(['convert', f'{run}/seen-{i:04}.ppm', other, '-compose', 'difference', '-composite', '-colorspace', 'Gray', '-scale', '12.5%',
                                   '-format', '%[fx:maxima*255]', 'info:'], check=True, capture_output=True, text=True).stdout
                   for other in meant[max(0, at - 1):at + 2]]
        worst = max(worst, (min(map(float, results)), at))
        passed += time
    for rest in glob.glob(f'{run}/seen-*.ppm'):
        os.remove(rest)
    print(f'{os.path.basename(path)}: {len(times)} pictures, {total / 1000:.1f} s, the worst place is {worst[0]:.0f} of 255 off, in picture {worst[1]}', flush=True)


def write_players(card, work, names):
    """Without names, the card has only one player again."""
    subprocess.run(['mdeltree', '-i', card, '::/menu/players'], stderr=subprocess.DEVNULL)
    if not names:
        return
    lines = ['[players]', f'count={len(names)}', 'current=', 'ask=1']
    for i, name in enumerate(names):
        lines += [f'[{i + 1}]', f'name={name}', f'color={i}'] + ([f'folder={name} - player 0000{i}'] if i else [])
    with open(f'{work}/list of players.ini', 'w', newline='\n') as f:
        f.write('\n'.join(lines) + '\n')
    subprocess.run(['mmd', '-i', card, '::/menu/players'], check=True)
    subprocess.run(['mcopy', '-i', card, f'{work}/list of players.ini', '::/menu/players/'], check=True)


def convert(run, script):
    in_sheets = set()
    for name, columns, titles in re.findall(r'^#sheet (\S+) (\d+) (.+)', script, re.M):
        make_sheet(run, name, int(columns), titles.split())
        in_sheets |= set(titles.lower().split())
        yield name
    for name in re.findall(r'^shot (\S+)', script, re.M):
        if name in in_sheets:
            continue
        subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', f'{run}/{name}.ppm', '-vf', CROP, '-c:v', 'libwebp', '-lossless', '1',
                        '-compression_level', '6', f'{IMAGES}/{name}.webp'], check=True)
        yield name
    for name, every, options in re.findall(r'^record (\S+) (\d+)(.*)', script, re.M):
        options = dict(re.findall(r'(\w+) (\d+)', options))
        pattern = prepare_clip(run, name, int(every), options)
        filters = f'{CROP},tmedian=radius=1' if 'steady' in options else CROP
        ready = f'{run}/ready-{name}-%04d.ppm'
        subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', pattern, '-vf', filters, ready], check=True)
        encode(ready, FIELDS_PER_SECOND / int(every), options, f'{IMAGES}/{name}.webp')
        check_clip(f'{IMAGES}/{name}.webp', ready)
        yield name


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    rom, card, *names = sys.argv[1:]
    os.makedirs(IMAGES, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=os.path.dirname(os.path.abspath(card))) as work:
        for path in sorted(glob.glob(f'{HERE}/scripts/*.txt')):
            name = os.path.splitext(os.path.basename(path))[0]
            if name not in names if names else name == 'setup':
                continue
            with open(path) as f:
                script = f.read().replace('\r', '')
            settings = {'first_run': '0', 'start_on': '1', 'screensaver_wait_seconds': '300', **dict(re.findall(r'^#! ([\w.]+)=(.*)', script, re.M))}
            sections = {'menu': {}}
            for key, value in settings.items():
                section, _, key = key.rpartition('.')
                sections.setdefault(section or 'menu', {})[key] = value
            with open(f'{work}/config.ini', 'w') as f:
                for section, values in sections.items():
                    f.write(f'[{section}]\n' + ''.join(f'{key}={value}\n' for key, value in values.items()))
            subprocess.run(['mcopy', '-o', '-i', card, f'{work}/config.ini', '::/menu/config.ini'], check=True)
            players = re.search(r'^#players (.+)', script, re.M)
            write_players(card, work, players[1].split() if players else [])
            run = f'{work}/{name}'
            os.makedirs(run)
            if 'pak 1 ' in script:
                paks = {'mine.pak': ['MARIO KART 64:60', 'WAVE RACE 64:1', 'CASTLEVANIA:14']}
                for pak, saves in paks.items():
                    subprocess.run([sys.executable, f'{HERE}/../emulator/make_pak.py', f'{run}/{pak}'] + saves, check=True)
            subprocess.run([f'{HERE}/../emulator/run.sh', rom, card, path, run] + (['RIG_CONTROLLERS=1'] if 'pak 1 ' in script else []),
                           check=True, stdout=subprocess.DEVNULL, env={**os.environ, 'RIG_NO_PNG': '1'})
            for picture in convert(run, script):
                print(f'{picture}.webp: {os.path.getsize(f"{IMAGES}/{picture}.webp") // 1024} KB', flush=True)
            shutil.rmtree(run)


if __name__ == '__main__':
    main()

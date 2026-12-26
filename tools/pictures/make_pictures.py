#!/usr/bin/env python3
"""make_pictures.py MENU_ROM CARD_IMAGE [NAME...]: makes the pictures and clips in docs/images. Run it in WSL.

Each file in scripts/ is a run of the emulator rig (see tools/emulator). "shot NAME" becomes NAME.webp, and what is between
"record NAME" and the next "record" becomes a clip that repeats. The number after NAME is how many fields apart
the pictures are. It has to be even, because the odd and even fields of an interlaced picture differ. After it, "hold 1" keeps the last
picture for a second, and "first 60" starts the clip at 60 percent of its length, for browsers that show only the first picture. Lines that start with "#! " are settings for config.ini,
in [menu] or with a section as in "#! menu_beta_flag.background_visualizer_enabled=1". "#sheet NAME 3 One Two_words" puts the shots
one, two_words and so on into one picture, 3 in a row, with their names.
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
CROP = 'crop=640:474:0:0'       # The last lines of a picture are memory that is not on the screen
FIELDS_PER_SECOND = 60000 / 1001


def picture_size(path):
    with open(path, 'rb') as f:
        return f.readline().split()[1:3]


def prepare_clip(run, name, every, options):
    """A game that starts has another resolution or a black screen. The clip ends before that. Returns the pattern of the frames."""
    frames = sorted(glob.glob(f'{run}/{name}-[0-9]*.ppm'))
    for i, path in enumerate(frames):
        with open(path, 'rb') as f:
            black = not any(f.read()[100000:-20000:7])
        if picture_size(path) != picture_size(frames[0]) or black:
            for rest in frames[i:]:
                os.remove(rest)
            frames = frames[:i]
            break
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
        pattern = prepare_clip(run, name, int(every), dict(re.findall(r'(\w+) (\d+)', options)))
        subprocess.run(['ffmpeg', '-v', 'error', '-y', '-framerate', str(FIELDS_PER_SECOND / int(every)), '-i', pattern,
                        '-vf', CROP, '-c:v', 'libwebp_anim', '-lossless', '0', '-quality', '75', '-compression_level', '6',
                        '-loop', '0', f'{IMAGES}/{name}.webp'], check=True)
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

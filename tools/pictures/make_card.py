#!/usr/bin/env python3
"""make_card.py FOLDER IMAGE: makes the card image for the pictures in the README.

FOLDER is laid out like an SD card, with games and box art. It gets a made-up history, so that no picture shows what somebody
really played, and one game gets a manual that is made here. The dates count from today, so make a new image before new
pictures. Needs mkfs.fat, mtools, ffmpeg and ImageMagick, in WSL or Linux.
"""
import calendar
import math
import os
import random
import shutil
import struct
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
DAY = 24 * 60 * 60

# Name of the file up to the first bracket, minutes played, days since then, favorite
PLAYED = [
    ('The Legend of Zelda - Ocarina of Time', 1890, 0, True), ('Mario Kart 64', 1260, 0, True), ('Star Fox 64', 415, 1, True),
    ('GoldenEye 007', 1545, 2, True), ('Paper Mario', 1130, 3, True), ('Diddy Kong Racing', 380, 5, False),
    ('Wave Race 64 - Kawasaki Jet Ski', 265, 6, False), ('Super Smash Bros.', 870, 8, True), ('Banjo-Kazooie', 690, 12, False),
    ('F-Zero X', 340, 15, False), ('Blast Corps', 175, 19, False), ('Pilotwings 64', 120, 27, False),
    ('Super Mario 64', 1410, 75, True), ('Tsumi to Batsu - Hoshi no Keishousha', 95, 81, True), ('Perfect Dark', 720, 96, True),
    ('Mischief Makers', 210, 110, True), ('Pokemon Snap', 160, 130, True), ('Harvest Moon 64', 980, 150, True),
]

PLAYLISTS = {
    'Four players tonight': ('Everything here is fun with four controllers, and takes five minutes to learn.', ['#SC64_VIEW=GRID'], [
        'Mario Kart 64', 'Super Smash Bros.', 'Mario Party 2', 'Diddy Kong Racing', 'GoldenEye 007', 'Bomberman 64', 'Mario Tennis', 'Perfect Dark']),
    'Racing': ('From karts to jet skis. Has its own theme.', ['#SC64_THEME=Retrowave'], [
        'F-Zero X', 'Wave Race 64 - Kawasaki Jet Ski', 'Mario Kart 64', 'Diddy Kong Racing', 'San Francisco Rush 2049', 'Beetle Adventure Racing!',
        'Excitebike 64', 'Star Wars Episode I - Racer', 'Wipeout 64', "Cruis'n USA", 'Extreme-G', 'Snowboard Kids']),
    'Made by Nintendo in 1996': ('The first year of the console.', [
        '#SC64_SMART_ROOT=/Nintendo 64', '#SC64_FILTER_YEAR=1996', '#SC64_FILTER_DEVELOPER=Nintendo', '#SC64_SMART_SORT=YEAR'], []),
}
MANUAL = ('Pilotwings 64', [       # Heading, picture in docs/images, text
    ('The menu\nin six pages', 'first', 'A manual made for this picture.'),
    ('Moving around', 'files', 'Up and down: choose a game\nC left and C right: change the tab\nA: open    B: go back\nStart: search and settings\nZ: covers    L: a random game'),
    ('What to play', 'discover', 'Discover shows what you played last,\ngames for tonight, games you never\nstarted, and favorites you forgot.'),
    ('The box', 'box', 'Z picks up the box. The stick turns it,\nR changes to the cartridge,\nand A starts the game.'),
    ('Cheats', 'cheats', 'Press Start on the page of a game,\nturn on what you want with A,\nand press Start again to play.'),
    ('Older saves', 'saves', 'The last 8 versions of each save\nstay on the card. Press R on the page\nof a game to put one back.'),
])


def find_games(root):
    games = {}
    for folder, folders, files in os.walk(root):
        if folder == root:
            folders[:] = [f for f in folders if f.lower() != 'menu']
        for name in files:
            if name.lower().endswith('.z64'):
                games.setdefault(name.split('(')[0].strip(), '/' + os.path.relpath(os.path.join(folder, name), root).replace(os.sep, '/'))
    return games


def write_history(root, games, now):
    played = [(games[name], minutes, days, favorite) for name, minutes, days, favorite in PLAYED if name in games]
    with open(f'{root}/menu/history.ini', 'w', newline='\n') as f:
        for group, paths in (('history', [p[0] for p in played]), ('favorite', [p[0] for p in played if p[3]])):
            f.write(f'[{group}]\n')
            for i, path in enumerate(paths):
                f.write(f'{i}_primary_path=sd:{path}\n{i}_type=1\n')
    with open(f'{root}/menu/playtime.ini', 'w', newline='\n') as f:
        f.write('[playtime]\n')
        for i, (path, minutes, days, _) in enumerate(played):
            last = now - days * DAY - (i + 1) * 1500
            count = min(5, minutes // 60 + 1)
            f.write(f'{i}_path=sd:{path}\n{i}_total={minutes * 60}\n{i}_last_played={last}\n{i}_play_count={minutes // 45 + 1}\n{i}_recent_count={count}\n')
            for n in range(count):
                length = (35 + (i * 17 + n * 23) % 50) * 60
                f.write(f'{i}_recent_{n}_duration={min(length, minutes * 60)}\n{i}_recent_{n}_ended_at={last - n * 3 * DAY}\n')
            f.write(f'{i}_last_session={(35 + i * 17 % 50) * 60}\n')


def write_playlists(root, games):
    os.makedirs(f'{root}/Playlists', exist_ok=True)
    for name, (text, rules, titles) in PLAYLISTS.items():
        with open(f'{root}/Playlists/{name}.m3u', 'w', newline='\n') as f:
            f.write('\n'.join([f'#SC64_DESC={text}'] + rules + [games[title] for title in titles if title in games]) + '\n')


def write_older_saves(root, path, now):
    """Empty saves with a few made-up copies, named as in src/menu/save_history.c."""
    def fnv(data):
        value = 0xCBF29CE484222325
        for byte in data:
            value = (value ^ byte) * 0x100000001B3 & 0xFFFFFFFFFFFFFFFF
        return value

    with open(root + path, 'rb') as f:
        header = f.read(64)
    folder, name = os.path.split(path)
    stem = os.path.splitext(name)[0]
    game = f'{header[59:63].decode()}-{header[63]:02X}-{header[16:24].hex().upper()}'
    title = stem.split('(')[0].rstrip()
    if len(title) > 21:
        title = f'{title[:6]}..{title[-13:]}'
    digits = max(8, 15 - len(title))
    copies = f'{root}/menu/save_history/{title} {fnv((game + stem.lower()).encode()):016X}'
    copies = copies[:len(copies) - 16] + copies[-digits:]
    os.makedirs(copies, exist_ok=True)
    os.makedirs(f'{root}{folder}/saves', exist_ok=True)
    for i, hours in enumerate((190, 142, 97, 50, 26, 3)):
        data = bytes([i + 1]) + bytes(32767)
        number, checksum = fnv(data) % 36 ** 6, ''
        while len(checksum) < 6:
            number, digit = divmod(number, 36)
            checksum = '0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ'[digit] + checksum
        date = time.strftime('%Y-%m-%d %H%M', time.gmtime(now - hours * 3600))
        for file in (f'{copies}/{i + 1:03} {date} {checksum}.sav', f'{root}{folder}/saves/{stem}.sav'):
            with open(file, 'wb') as f:
                f.write(data)


def write_music(path):
    """A few chords with drums, so that there is something to see in the music player and the visualizers."""
    rate, seconds = 44100, 16
    samples, noise = bytearray(), random.Random(1)
    chords = [(220, 262, 330, 392), (175, 220, 262, 330), (131, 262, 330, 392), (196, 247, 294, 392)]
    for i in range(rate * seconds):
        t = i / rate
        chord = chords[int(t / 2) % 4]
        beat, step = t % 0.5, t % 0.25
        value = 1.1 * math.sin(2 * math.pi * (50 * beat + 6 * (1 - math.exp(-beat * 30)))) * math.exp(-beat * 9)     # Drum
        value += 0.4 * noise.uniform(-1, 1) * math.exp(-((t - 0.5) % 1) * 22)                                        # Snare
        value += 0.35 * math.sin(2 * math.pi * chord[0] / 2 * t) * min(1, beat * 4)
        value += 0.4 * math.sin(2 * math.pi * chord[int(t * 4) % 4] * 2 * t) * math.exp(-step * 9)
        value += sum(0.08 * math.sin(2 * math.pi * f * t) for f in chord) * min(1, beat * 3)
        samples += struct.pack('<h', int(math.tanh(value) * 30000))
    subprocess.run(['ffmpeg', '-v', 'error', '-y', '-f', 's16le', '-ar', str(rate), '-ac', '1', '-i', '-', '-ac', '2', '-b:a', '128k', path],
                   input=bytes(samples), check=True)


def write_manual(root):
    game, pages = MANUAL
    with tempfile.TemporaryDirectory() as folder:
        for i, (heading, picture, text) in enumerate(pages):
            first = i == 0
            subprocess.run([
                'convert', '-size', '1240x1760', 'xc:#2b4c9b' if first else 'xc:#f6f1e4', '-fill', '#ffd23f' if first else '#c4161c',
                '-draw', 'rectangle 0,1500 1240,1760' if first else 'rectangle 0,0 1240,250',
                '-font', 'DejaVu-Sans-Bold', '-pointsize', '120' if first else '88', '-fill', '#ffd23f' if first else 'white', '-annotate', '+90+210' if first else '+90+160', heading,
                '(', f'{HERE}/../../docs/images/{picture}.webp[0]', '-filter', 'point', '-resize', '1060x', ')', '-geometry', '+90+480' if first else '+90+330', '-composite',
                '-font', 'DejaVu-Sans', '-pointsize', '52', '-interline-spacing', '30', '-fill', '#2b4c9b' if first else '#26231f', '-annotate', '+90+1650' if first else '+90+1230', text,
                '-pointsize', '40', '-gravity', 'south', '-annotate', '+0+40', '' if first else str(i + 1), '-depth', '8', f'PNG24:{folder}/{i + 1:04}.png'], check=True)
        subprocess.run([sys.executable, f'{HERE}/../manuals/make_manuals.py', root, folder, '--game', game, '--again'], check=True, stdout=subprocess.DEVNULL)


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    root, image = sys.argv[1:]
    now = calendar.timegm(time.localtime())     # The clock of the console has the local time
    os.makedirs(f'{root}/menu', exist_ok=True)
    games = find_games(root)
    write_history(root, games, now)
    write_manual(root)
    write_playlists(root, games)
    shutil.rmtree(f'{root}/menu/save_history', ignore_errors=True)
    write_older_saves(root, games[PLAYED[0][0]], now)
    os.makedirs(f'{root}/Music', exist_ok=True)
    if not os.path.exists(f'{root}/Music/Four chords.mp3'):
        write_music(f'{root}/Music/Four chords.mp3')
    os.makedirs(f'{root}/menu/music', exist_ok=True)
    shutil.copy(f'{root}/Music/Four chords.mp3', f'{root}/menu/music/menu.mp3')
    for tool in ('covers/make_cover_pack.py', 'library/make_library_index.py'):
        subprocess.run([sys.executable, f'{HERE}/../{tool}', root], check=True, stdout=subprocess.DEVNULL)

    size = int(subprocess.run(['du', '-sm', '--apparent-size', root], check=True, capture_output=True, text=True).stdout.split()[0])
    if os.path.exists(image):
        os.remove(image)
    with open(image, 'wb') as f:
        f.truncate((size * 5 // 4 + 256) << 20)
    # With fewer than 65525 clusters it would be FAT16, and the menu can't read the card.
    sectors = 64
    while (os.path.getsize(image) // 512 - 2048) // sectors < 66000:
        sectors //= 2
    subprocess.run(['mkfs.fat', '-F', '32', '-s', str(sectors), '-n', 'N64', image], check=True, stdout=subprocess.DEVNULL)
    subprocess.run(['mcopy', '-s', '-Q', '-i', image] + sorted(os.path.join(root, n) for n in os.listdir(root)) + ['::/'], check=True)
    print(f'{image}: {size} MB')


if __name__ == '__main__':
    main()

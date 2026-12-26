#!/usr/bin/env python3
"""Makes manuals for a small card from drawn pages. Only the matching is tested without ImageMagick."""
import contextlib
import io
import os
import shutil
import struct
import sys
import tempfile
import zipfile

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools', 'manuals'))
import make_manuals as tool   # noqa: E402

GAMES = {
    'Super Racer 64 (USA).z64': b'NSRE', 'Super Racer 64 (Europe).z64': b'NSRP', 'Super Racer 2 (USA).z64': b'NS2E',
    'The Puzzle - Deluxe (USA).z64': b'NPZE', 'My Homebrew.z64': b'NEDE',
    'Hacks/A Racer Hack.z64': b'NSRE', 'Bomb Party (USA).z64': b'NBPE', 'A/Bomb Party (Japan) [T-En by X].z64': b'NXPE',
    'A/Super Racer 64 (Japan) [T-En by X].z64': b'NSRE',
}


def write(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'wb') as f:
        f.write(data)


def rom(code, number):
    data = bytearray(64)
    data[:4] = b'\x80\x37\x12\x40'
    data[0x10:0x18] = struct.pack('>Q', number)
    data[0x3B:0x3F] = code
    return bytes(data)


def page(width, height, color):
    """A BMP with a black frame around a color, inside a white margin."""
    lines = []
    for y in range(height):
        def pixel(x):
            edge = min(x, y, width - 1 - x, height - 1 - y)
            return b'\xff\xff\xff' if edge < 4 else b'\0\0\0' if edge < 8 else color
        line = b''.join(map(pixel, range(width)))
        lines.append(line + bytes(-len(line) % 4))
    pixels = b''.join(lines)
    return struct.pack('<2sIIIIiiHHIIiiII', b'BM', 54 + len(pixels), 0, 54, 40, width, height, 1, 24, 0, len(pixels), 0, 0, 0, 0) + pixels


def pdf(colors):
    """A PDF with a page for each color."""
    count = len(colors)
    kids = ' '.join(f'{3 + i * 2} 0 R' for i in range(count))
    objects = ['<</Type/Catalog/Pages 2 0 R>>', f'<</Type/Pages/Count {count}/Kids[{kids}]>>']
    for i, color in enumerate(colors):
        draw = f'{color} rg 0 0 200 280 re f'
        objects += [f'<</Type/Page/Parent 2 0 R/MediaBox[0 0 200 280]/Contents {4 + i * 2} 0 R>>', f'<</Length {len(draw)}>>stream\n{draw}\nendstream']
    data, places = '%PDF-1.4\n', []
    for i, text in enumerate(objects, 1):
        places.append(len(data))
        data += f'{i} 0 obj{text}endobj\n'
    table = ''.join(f'{place:010} 00000 n \n' for place in places)
    return (f'{data}xref\n0 {len(objects) + 1}\n0000000000 65535 f \n{table}'
            f'trailer<</Size {len(objects) + 1}/Root 1 0 R>>\nstartxref\n{len(data)}\n%%EOF\n').encode()


def run(*arguments):
    sys.argv = ['make_manuals.py', *arguments]
    out = io.StringIO()
    status = 0
    with contextlib.redirect_stdout(out):
        out.reconfigure = lambda **_: None
        try:
            tool.main()
        except SystemExit as end:
            status = end.code
    return status, out.getvalue()


def read(path):
    with open(path, 'rb') as f:
        data = f.read()
    magic, version, count, table_size, checksum = tool.HEADER.unpack_from(data)
    assert (magic, version) == (0x4D414E4C, 1) and len(data) % 512 == 0
    value = 0x811C9DC5
    for word, in struct.iter_unpack('>I', data[16:16 + table_size]):
        value = (value ^ word) * 0x01000193 & 0xFFFFFFFF
    assert value == checksum
    sheets = [[tool.PICTURE.unpack_from(data, 16 + (i * 3 + k) * 8) for k in range(3)] for i in range(count)]
    for offset, width, height in sum(sheets, []):
        assert (width == 0) == (offset == 0) and width % 16 == 0 and offset % 512 == 0 and offset + width * height // 2 <= len(data)
    return sheets


def test_matching(library):
    def stem(name):
        game, similar = library.find(name)
        return game.stem if game else [g.stem for g in similar]
    assert stem('Super Racer 64 (USA) (Rev A)') == 'Super Racer 64 (USA)'
    assert stem('Super Racer 64 (Europe) (En,Fr)') == 'Super Racer 64 (Europe)'
    assert stem('64 - super racer') == 'Super Racer 64 (USA)'
    assert stem('Puzzle, The - Deluxe') == 'The Puzzle - Deluxe (USA)'
    assert stem('Puzzle') == ['The Puzzle - Deluxe (USA)']
    assert stem('Bomb Party (USA)') == 'Bomb Party (USA)'
    assert stem('Super Racer 3') == []                  # Not part 2
    assert stem('Super Racers 64') == ['Super Racer 64 (USA)']
    assert library.find_given('nsre').stem == 'Super Racer 64 (USA)'       # Not the hack
    assert library.find_given('A Racer Hack.z64').hack
    assert stem('') == [] and stem('(USA)') == []


def test_making(card, scans):
    manuals = os.path.join(card, 'menu', 'manuals')
    os.mkdir(scans)
    with zipfile.ZipFile(os.path.join(scans, 'Super Racer 64.cbz'), 'w') as archive:
        for i in (10, 9, 1):
            archive.writestr(f'p{i}.bmp', page(200 + i, 280, b'\x20\x40\xc0'))
        archive.writestr('notes.txt', 'x')
    for i in range(2):
        write(os.path.join(scans, 'My Homebrew', f'{i}.bmp'), page(300, 200, b'\x40\xc0\x20'))
    write(os.path.join(scans, 'Super Racers 2', '1.bmp'), page(100, 140, b'\xc0\x20\x40'))
    write(os.path.join(scans, 'The Puzzle Deluxe.zip'), b'not a zip')

    status, text = run(card, scans, '--list')
    assert status == 1 and not os.path.exists(manuals) and 'Super Racer 64  ->  Super Racer 64 (USA)' in text
    status, text = run(card, scans)
    assert status == 1 and 'maybe Super Racer 2 (USA)' in text
    assert sorted(os.listdir(manuals)) == ['My Homebrew.manual', 'Super Racer 64 (NSRE).manual']
    with open(os.path.join(card, 'Playlists', 'Games with a manual.m3u')) as f:
        assert f.read() == '#EXTM3U\n# Made by make_manuals.py\n/My Homebrew.z64\n/Super Racer 64 (USA).z64\n'

    sheets = read(os.path.join(manuals, 'Super Racer 64 (NSRE).manual'))
    assert len(sheets) == 3 and all(s[0][2] == 432 and s[1][1] == 576 and s[2][1] == 0 for s in sheets)
    sheets = read(os.path.join(manuals, 'My Homebrew.manual'))
    assert len(sheets) == 2 and sheets[0][0][1:] == (576, 384) and sheets[0][1][1] == sheets[0][2][1] == 576

    status, text = run(card, os.path.join(scans, 'My Homebrew'))
    assert status == 0 and 'already there' in text
    status, _ = run(card, os.path.join(scans, 'Super Racers 2'), os.path.join(scans, 'My Homebrew'), '--game', 'ns2e', '--single')
    assert status == 0
    sheets = read(os.path.join(manuals, 'Super Racer 2 (NS2E).manual'))
    assert len(sheets) == 3 and all(s[2][1] == 0 for s in sheets)

    # The manual from the region of the game wins, wherever it is in the list.
    for region, height in (('Europe', 280), ('USA', 300)):
        write(os.path.join(card, 'two', f'Super Racer 64 ({region})', '1.bmp'), page(200, height, b'\x20\x40\xc0'))
    os.remove(os.path.join(card, 'Super Racer 64 (Europe).z64'))
    _, text = run(card, os.path.join(card, 'two'), '--list')
    assert 'Super Racer 64 (USA)  ->  Super Racer 64 (USA)' in text and 'already gets Super Racer 64 (USA)' in text

    # What only looks like a picture isn't given to ImageMagick, and doesn't stop the others.
    bad = os.path.join(scans, 'bad')
    write(os.path.join(bad, 'Super Racer 64', '1.png'), b'<svg xmlns="http://www.w3.org/2000/svg" width="10" height="10"/>')
    write(os.path.join(bad, 'Super Racer 2', '1.png'), page(100, 140, b'\xc0\x20\x40'))
    status, text = run(card, bad, '--again')
    assert status == 1 and 'page 1 is not a picture' in text and '(NS2E).manual: 1 pages' in text
    assert not [name for name in os.listdir(manuals) if name.endswith('.tmp')]
    assert len(read(os.path.join(manuals, 'Super Racer 64 (NSRE).manual'))) == 3

    playlist = os.path.join(card, 'Playlists', 'Games with a manual.m3u')
    write(playlist, b'#EXTM3U\n/mine.z64\n')
    assert 'yours' in run(card)[1]
    with open(playlist, 'rb') as f:
        assert f.read() == b'#EXTM3U\n/mine.z64\n'


def test_older(card):
    metadata = os.path.join(card, 'menu', 'metadata')
    game = os.path.join(metadata, 'N', 'P', 'Z', 'E')
    older = os.path.join(game, 'manual')

    def picture(color):
        return struct.pack('>IIII', 0x4E494D47, 64, 32, 4096) + color * 2048
    write(os.path.join(game, 'boxart_front.png'), page(20, 20, b'\0\0\0'))
    write(os.path.join(metadata, 'N', 'S', 'R', 'E', 'boxart_front.png'), page(20, 20, b'\0\0\0'))
    write(os.path.join(older, 'manifest.ini'), b'[manual]\npage_count=2\npages_dir=p\nzoom_dir=z\n')
    write(os.path.join(older, 'cover.png'), page(20, 20, b'\0\0\0'))
    write(os.path.join(older, 'p', '0001.png.nimg'), picture(b'\xf8\x01'))
    write(os.path.join(older, 'p', '0002.png.nimg'), picture(b'\xf8\x01'))
    write(os.path.join(older, 'z', '0002.png.nimg'), picture(b'\x07\xc1'))
    path = os.path.join(card, 'menu', 'manuals', 'The Puzzle - Deluxe (NPZE).manual')
    for source in (metadata, game):
        status, text = run(card, source, '--again')
        assert status == 0 and '1/1 ' in text, text
        sheets = read(path)
        assert len(sheets) == 2 and sheets[0][0][1:] == (576, 288)
        with open(path, 'rb') as f:
            data = f.read()
        # The sharper picture where there is one
        assert [data[sheet[0][0]:][:2] for sheet in sheets] == [b'\xf8\x01', b'\x07\xc1']


def test_pdf(card):
    path = os.path.join(card, 'pdf', 'Super Racer 2 (USA).pdf')
    write(path, pdf(['1 0 0', '0 1 0', '0 0 1']))
    status, text = run(card, path, '--again')
    assert status == 0 and '3 pages' in text, text
    path = os.path.join(card, 'menu', 'manuals', 'Super Racer 2 (NS2E).manual')
    sheets = read(path)
    with open(path, 'rb') as f:
        data = f.read()
    assert [data[sheet[1][0]:][:2] for sheet in sheets] == [b'\xf8\x01', b'\x07\xc1', b'\x00\x3f']


def test_kinds(folder):
    path = os.path.join(folder, 'start')
    for start, kind in ((b'P6\n4 4\n255\n', 'ppm'), (b'\xff\xd8\xff\xe0', 'jpeg'), (b'RIFF1234WEBP', 'webp'), (b'<svg', None), (b'%!PS', None), (b'', None)):
        write(path, start)
        assert tool.kind_of(path) == kind, start


def main():
    with tempfile.TemporaryDirectory() as folder:
        card, scans = os.path.join(folder, 'card'), os.path.join(folder, 'scans')
        for i, (name, code) in enumerate(GAMES.items()):
            write(os.path.join(card, name), rom(code, i + 1))
        test_matching(tool.Library(card))
        test_kinds(folder)
        if shutil.which('magick') or os.name != 'nt' and shutil.which('convert'):
            test_making(card, scans)
            test_older(card)
            if shutil.which('pdftoppm'):
                test_pdf(card)
            else:
                print('pdftoppm is missing, so no PDF was tried')
        else:
            print('ImageMagick is missing, so no manual was made')


if __name__ == '__main__':
    main()

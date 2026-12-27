#!/usr/bin/env python3
"""Packs the emulators for a release: make_zip.py SOURCES BUILT OUT

SOURCES is from get.py, BUILT from build.sh. OUT gets emulators.zip,
emulators-source.zip with everything to build the same files again, and tools/setup/emulators.json is updated.
An emulator with "left out" in sources.json is in neither zip.
"""
import hashlib
import json
import os
import subprocess
import sys
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
REPOSITORY = os.path.normpath(os.path.join(HERE, '..', '..'))
sys.path.insert(0, os.path.join(REPOSITORY, 'tools', 'setup'))
from project import HOME_PAGE     # noqa: E402

RELEASE = 'emulators-1'
LIST = os.path.join(REPOSITORY, 'tools', 'setup', 'emulators.json')
CREDITS = 'menu/emulators/credits.txt'
DATE = (2026, 1, 1, 0, 0, 0)    # The same files give the same zip
NOT_NEEDED = ('.exe', '.dll', '.nes', 'n64_bootcode.bin')      # Programs for Windows, two demos without a license, code of Nintendo

INTRO = f"""Emulators for the N64 menu

These programs run games of other consoles on the N64. Other people wrote them. They are built from the source at the
commits below, and what was changed is in the source. No games are in here.

Without the setup tool: copy the folder "menu" to the card.

Source:  {HOME_PAGE}/releases/download/{RELEASE}/emulators-source.zip
Guide:   {HOME_PAGE}/blob/main/docs/18_emulators.md
"""


def read(path):
    with open(path, 'rb') as f:
        return f.read()


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def write_zip(path, files):
    with zipfile.ZipFile(path, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as target:
        for name, data in sorted(files.items()):
            entry = zipfile.ZipInfo(name, DATE)
            entry.compress_type, entry.external_attr = zipfile.ZIP_DEFLATED, 0o100644 << 16
            target.writestr(entry, data)
    print(f'{len(files)} files, {os.path.getsize(path) / 1e6:.1f} MB: {path}')


def git(*command):
    return subprocess.run(['git', *command], check=True, capture_output=True).stdout


def credits_page(chosen, sources, built):
    parts = [INTRO]
    for source in chosen.values():
        lines = [source['title'] + (f' for {source["systems"]}' if 'systems' in source else ''), f'By {source["author"]}',
                 f'{source["url"]}, commit {source["commit"]} of {source["date"]}', f'License: {source["license"]}']
        if 'file' in source:
            lines.insert(1, f'File: {source["file"]}, SHA-256 {sha256(built[source["file"]])}')
        parts.append('\n'.join(lines) + '\n')
    if 'Press-F-Ultra' in chosen:
        parts.append('Tuffy, the font of Press F Ultra\nBy Thatcher Ulrich, Karoly Barta and Michael Evans\nLicense: public domain\n')
    for name, source in chosen.items():
        for title, file in {source['title']: source['text'], **source.get('more texts', {})}.items():
            text = read(os.path.join(sources, name, file)).decode('utf-8').replace('\r\n', '\n').strip('\n')
            parts.append(f'{"=" * 100}\n{title}: license\n{"=" * 100}\n\n{text}\n')
    with open(os.path.join(REPOSITORY, 'docs', 'licenses.txt'), encoding='utf-8') as f:
        others = f.read().split('=' * 100 + '\n')
    for heading, text in zip(others[1::2], others[2::2]):
        if heading.startswith(('FatFs', 'newlib')):     # In all programs that are built with libdragon
            parts.append(f'{"=" * 100}\n{heading}{"=" * 100}\n{text}')
    return '\n'.join(parts).encode()


def pack_sources(chosen, sources):
    files = {}
    for name, source in chosen.items():
        assert read(os.path.join(sources, name + '.commit')).decode().strip() == source['commit'], f'{name} is at another commit. Run get.py.'
        files[f'sources/{name}.commit'] = (source['commit'] + '\n').encode()
        root = os.path.join(sources, name)
        for folder, _, names in os.walk(root):
            for file in names:
                if not file.lower().endswith(NOT_NEEDED):
                    path = os.path.join(folder, file)
                    files[f'sources/{name}/{os.path.relpath(path, root).replace(os.sep, "/")}'] = read(path)
    for path in git('-C', REPOSITORY, 'ls-files', '--', 'tools/emulators').decode().split():
        files[f'build/{path[len("tools/emulators/"):]}'] = read(os.path.join(REPOSITORY, path)).replace(b'\r\n', b'\n')
    files['HOW TO BUILD.txt'] = ('Build and install the toolchain of libdragon and the library, both from sources/libdragon.\n'
                                 'Then: N64_INST=TOOLCHAIN bash build/build.sh sources OUT\n').encode()
    return files


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    sources, folder, out = sys.argv[1:]
    with open(os.path.join(HERE, 'sources.json'), encoding='utf-8') as f:
        chosen = {name: source for name, source in json.load(f).items() if 'left out' not in source}
    shown = {name: source for name, source in chosen.items() if not source.get('tool')}
    built = {source['file']: read(os.path.join(folder, source['file'])) for source in chosen.values() if 'file' in source}

    os.makedirs(out, exist_ok=True)
    package = {f'menu/emulators/{name}': data for name, data in built.items()}
    package[CREDITS] = credits_page(shown, sources, built)
    write_zip(os.path.join(out, 'emulators.zip'), package)
    write_zip(os.path.join(out, 'emulators-source.zip'), pack_sources(chosen, sources))

    known = {}
    if os.path.exists(LIST):
        with open(LIST, encoding='utf-8') as f:
            known = json.load(f)
    data = read(os.path.join(out, 'emulators.zip'))
    versions = {name: list(dict.fromkeys([sha256(content), *known.get('versions', {}).get(name, [])])) for name, content in built.items()}
    credits = list(dict.fromkeys([sha256(package[CREDITS]), *known.get('credits', [])]))
    with open(LIST, 'w', encoding='utf-8', newline='\n') as f:
        json.dump({'release': RELEASE, 'files': {'emulators.zip': [len(data), sha256(data)]}, 'versions': versions, 'credits': credits}, f, indent=1)
        f.write('\n')


if __name__ == '__main__':
    main()

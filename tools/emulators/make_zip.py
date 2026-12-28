#!/usr/bin/env python3
"""Packs the emulators for a release: make_zip.py SOURCES BUILT OUT

SOURCES is from get.py, BUILT from build.sh. It stops if a file in BUILT was not built from exactly SOURCES, or if
SOURCES is not what the commits in sources.json have. OUT gets emulators.zip,
emulators-source.zip with everything to build the same files again, and tools/setup/emulators.json is updated.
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
from project import HOME_PAGE, NAME     # noqa: E402

RELEASE = 'v1.0.0'
LIST = os.path.join(REPOSITORY, 'tools', 'setup', 'emulators.json')
CREDITS = 'menu/emulators/credits.txt'
DATE = (2026, 1, 1, 0, 0, 0)    # The same files give the same zip
NOT_NEEDED = ('.exe', '.dll', '.nes', 'n64_bootcode.bin')      # Programs for Windows, two demos without a license, code of Nintendo

INTRO = f"""Emulators for {NAME}

These programs run games of other consoles on the N64. Other people wrote them. They are built from the source at the
commits below, and what was changed is in the source. No games are in here.

To add them to a card by hand: copy the four programs to the folder menu/emulators on it.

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


def left_out(name):
    return name.lower().endswith(NOT_NEEDED)


def files_in(root):
    """The path of every file in a folder, by its name with slashes."""
    files = {}
    for folder, _, names in os.walk(root):
        for name in names:
            path = os.path.join(folder, name)
            if not os.path.islink(path):
                files[os.path.relpath(path, root).replace(os.sep, '/')] = path
    return files


def check_source(name, commit, sources):
    """Every file has to be as in the commit, and no other may be there."""
    if read(os.path.join(sources, name + '.commit')).decode().strip() != commit:
        sys.exit(f'{name} is at another commit than in sources.json. Run get.py.')
    listed = {}
    for entry in git(f'--git-dir={os.path.join(sources, name + ".git")}', 'ls-tree', '-rz', commit).decode().split('\0')[:-1]:
        (mode, _, blob), path = entry.split('\t')[0].split(), entry.split('\t')[1]
        if mode in ('100644', '100755'):
            listed[path] = blob
        elif mode == '120000':
            listed[path] = None     # A link, which Windows gets as a file
    found = files_in(os.path.join(sources, name))
    for path in sorted(listed.keys() | found.keys()):
        if path in listed and listed[path] is None:
            continue
        data = read(found[path]) if path in found else b''
        if path not in listed or path not in found or hashlib.sha1(b'blob %d\0' % len(data) + data).hexdigest() != listed[path]:
            sys.exit(f'{name}/{path} is not as in commit {commit}. Run get.py.')


def folder_checksum(root):
    """The same as folder_checksum in build.sh."""
    files = {name.encode(): path for name, path in files_in(root).items() if not left_out(name)}
    return sha256(b''.join(f'{sha256(read(files[name]))} *./'.encode() + name + b'\n' for name in sorted(files)))


def check_built(chosen, sources, folder):
    """Compares built-from.txt with what goes into the two zips."""
    try:
        written = read(os.path.join(folder, 'built-from.txt')).decode().splitlines()
    except FileNotFoundError:
        sys.exit(f'{folder} has no built-from.txt, so nobody knows what the emulators were built from. Run build.sh.')
    expected = [f'source {name} {source["commit"]} {folder_checksum(os.path.join(sources, name))}' for name, source in chosen.items()]
    scripts = [path for path in build_files() if path == 'build.sh' or path.endswith('.patch')]
    expected += [f'script {path} {sha256(build_files()[path])}' for path in scripts]
    expected += [f'file {source["file"]} {sha256(read(os.path.join(folder, source["file"])))}' for source in chosen.values() if 'file' in source]
    for line in sorted(set(expected) ^ set(written)):
        print(f'{"now  " if line in expected else "built"} {line}')
    if set(expected) != set(written):
        sys.exit('The emulators were not built from these sources. Run build.sh.')


def build_files():
    paths = git('-C', REPOSITORY, 'ls-files', '--', 'tools/emulators').decode().split()
    return {path[len('tools/emulators/'):]: read(os.path.join(REPOSITORY, path)).replace(b'\r\n', b'\n') for path in paths}


def credits_page(chosen, sources, built):
    parts = [INTRO]
    for source in chosen.values():
        lines = [source['title'] + (f' for {source["systems"]}' if 'systems' in source else ''), f'By {source["author"]}',
                 f'{source["url"]}, commit {source["commit"]} of {source["date"]}', f'License: {source["license"]}']
        if 'based on' in source:
            lines.insert(3, 'Based on ' + ' and '.join(source['based on']))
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


def pack_sources(chosen, sources, folder):
    files = {}
    for name, source in chosen.items():
        files[f'sources/{name}.commit'] = (source['commit'] + '\n').encode()
        for file, path in files_in(os.path.join(sources, name)).items():
            if not left_out(file):
                files[f'sources/{name}/{file}'] = read(path)
    files.update({f'build/{path}': data for path, data in build_files().items()})
    files['built-from.txt'] = read(os.path.join(folder, 'built-from.txt'))
    files['HOW TO BUILD.txt'] = ('Build and install the toolchain of libdragon and the library, both from sources/libdragon.\n'
                                 'Then: N64_INST=TOOLCHAIN bash build/build.sh sources OUT\n'
                                 'OUT/built-from.txt is then the same as built-from.txt here.\n').encode()
    return files


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    sources, folder, out = sys.argv[1:]
    with open(os.path.join(HERE, 'sources.json'), encoding='utf-8') as f:
        chosen = json.load(f)
    shown = {name: source for name, source in chosen.items() if not source.get('tool')}
    for name, source in chosen.items():
        check_source(name, source['commit'], sources)
    check_built(chosen, sources, folder)
    built = {source['file']: read(os.path.join(folder, source['file'])) for source in chosen.values() if 'file' in source}

    os.makedirs(out, exist_ok=True)
    package = {f'menu/emulators/{name}': data for name, data in built.items()}
    package[CREDITS] = credits_page(shown, sources, built)
    write_zip(os.path.join(out, 'emulators.zip'), package)
    write_zip(os.path.join(out, 'emulators-source.zip'), pack_sources(chosen, sources, folder))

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

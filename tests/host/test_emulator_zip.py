#!/usr/bin/env python3
"""tools/emulators: the packing stops when an emulator was not built from the sources that are packed."""
import contextlib
import io
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
EMULATORS = os.path.join(HERE, '..', '..', 'tools', 'emulators')
sys.dont_write_bytecode = True
sys.path.insert(0, EMULATORS)
import make_zip     # noqa: E402

PROGRAMS = {'neon64v2': 'neon64bu.rom', 'sodium64': 'sodium64.z64', 'smsplus64': 'smsPlus64.z64', 'Press-F-Ultra': 'Press-F.z64', 'libdragon': None}


def write(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'wb') as f:
        f.write(data)


def git(folder, *command):
    settings = ['-c', 'user.name=t', '-c', 'user.email=t@example.com', '-c', 'core.autocrlf=false', '-c', 'commit.gpgsign=false']
    return subprocess.run(['git', *settings, f'--git-dir={folder}.git', f'--work-tree={folder}', *command], check=True, capture_output=True, text=True).stdout.strip()


def refused(chosen, sources, built):
    """The message, or None if everything fits."""
    try:
        with contextlib.redirect_stdout(io.StringIO()) as shown:
            for name, source in chosen.items():
                make_zip.check_source(name, source['commit'], sources)
            make_zip.check_built(chosen, sources, built)
    except SystemExit as stop:
        return shown.getvalue() + str(stop)
    return None


def shell_checksum(folder):
    """What the function in build.sh gives."""
    with open(os.path.join(EMULATORS, 'build.sh'), encoding='utf-8', newline='') as f:
        script = f.read().replace('\r\n', '\n')
    functions = re.search(r'^checksum\(\) .*?^}\n', script, re.M | re.S).group(0)
    return subprocess.run(['bash', '-c', f'set -eo pipefail; export LC_ALL=C\n{functions}folder_checksum "$1"', '-', folder],
                          check=True, capture_output=True, text=True).stdout.strip()


def main():
    make_zip.build_files = lambda: {'build.sh': b'build', 'patches/a.patch': b'patch', 'get.py': b'get'}
    with tempfile.TemporaryDirectory() as folder:
        sources, built = os.path.join(folder, 'sources'), os.path.join(folder, 'built')
        chosen, lines = {}, []
        for name, program in PROGRAMS.items():
            root = os.path.join(sources, name)
            for file, data in {'main.c': name.encode(), 'B/two words.c': b'1\r\n2\r\n', 'b.c': b'', '.hidden': b'x', 'demo.NES': b'left out'}.items():
                write(os.path.join(root, file), data)
            git(root, 'init', '-q')
            git(root, 'add', '-A')
            git(root, 'commit', '-qm', 'one')
            chosen[name] = {'commit': git(root, 'rev-parse', 'HEAD'), **({'file': program} if program else {})}
            write(root + '.commit', chosen[name]['commit'].encode() + b'\n')
            assert make_zip.folder_checksum(root) == shell_checksum(root)
            lines.append(f'source {name} {chosen[name]["commit"]} {shell_checksum(root)}')
            if program:
                write(os.path.join(built, program), program.encode())
                lines.append(f'file {program} {make_zip.sha256(program.encode())}')
        lines += [f'script build.sh {make_zip.sha256(b"build")}', f'script patches/a.patch {make_zip.sha256(b"patch")}']
        record = os.path.join(built, 'built-from.txt')
        complete = '\n'.join(lines).encode() + b'\n'
        assert 'no built-from.txt' in refused(chosen, sources, built)
        write(record, complete)
        assert refused(chosen, sources, built) is None

        for name, program in PROGRAMS.items():
            root = os.path.join(sources, name)
            if program:     # An older or newer program put in its place
                write(os.path.join(built, program), b'other')
                assert f'file {program}' in refused(chosen, sources, built)
                write(os.path.join(built, program), program.encode())
            # A source that was changed after get.py, or has a file too many or too few
            write(os.path.join(root, 'main.c'), b'changed')
            assert f'{name}/main.c is not as in commit' in refused(chosen, sources, built)
            os.remove(os.path.join(root, 'main.c'))
            assert f'{name}/main.c is not as in commit' in refused(chosen, sources, built)
            write(os.path.join(root, 'main.c'), name.encode())
            write(os.path.join(root, 'new.c'), b'')
            assert f'{name}/new.c is not as in commit' in refused(chosen, sources, built)
            os.remove(os.path.join(root, 'new.c'))

            # The list names a newer commit: before get.py, and after get.py without a new build
            old = chosen[name]['commit']
            write(os.path.join(root, 'main.c'), b'newer')
            git(root, 'commit', '-qam', 'two')
            chosen[name]['commit'] = git(root, 'rev-parse', 'HEAD')
            assert f'{name} is at another commit' in refused(chosen, sources, built)
            write(root + '.commit', chosen[name]['commit'].encode() + b'\n')
            assert f'source {name} {old}' in refused(chosen, sources, built)
            chosen[name]['commit'] = old
            write(root + '.commit', old.encode() + b'\n')
            write(os.path.join(root, 'main.c'), name.encode())
            assert refused(chosen, sources, built) is None

        make_zip.build_files = lambda: {'build.sh': b'other', 'patches/a.patch': b'patch'}
        assert 'script build.sh' in refused(chosen, sources, built)


if __name__ == '__main__':
    main()

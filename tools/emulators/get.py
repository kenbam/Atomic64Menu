#!/usr/bin/env python3
"""Gets the sources of the emulators at the commits in sources.json: get.py FOLDER

Only this step needs the internet. A commit that changes its content or is gone stops it. Read the changes before a
commit in sources.json is moved. build.sh makes the emulators from the folder, without network.
"""
import json
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))


def git(folder, *command):
    return subprocess.run(['git', '-C', folder, *command], check=True, capture_output=True, text=True).stdout.strip()


def get(folder, source):
    """Files only, without history, submodules and the configuration of Git."""
    clone = folder + '.git'
    if not os.path.exists(clone):
        subprocess.run(['git', 'init', '-q', '--bare', clone], check=True)
    os.makedirs(os.path.join(clone, 'info'), exist_ok=True)
    git(clone, 'fetch', '-q', '--depth', '1', source['url'], source['commit'])
    if git(clone, 'rev-parse', source['commit'] + '^{commit}') != source['commit']:
        sys.exit(f'{source["url"]} did not send {source["commit"]}')
    with open(os.path.join(clone, 'info', 'attributes'), 'w', encoding='ascii') as f:
        f.write('* -text -filter -ident\n')     # The files exactly as in the commit, on Windows too
    shutil.rmtree(folder, ignore_errors=True)
    os.makedirs(folder)
    git(clone, '-c', 'core.autocrlf=false', '--work-tree', os.path.abspath(folder), 'checkout', '-q', '-f', source['commit'], '--', '.')
    with open(folder + '.commit', 'w', encoding='ascii', newline='\n') as f:
        f.write(source['commit'] + '\n')


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    with open(os.path.join(HERE, 'sources.json'), encoding='utf-8') as f:
        sources = json.load(f)
    os.makedirs(sys.argv[1], exist_ok=True)
    for name, source in sources.items():
        get(os.path.join(sys.argv[1], name), source)
        print(f'{name} {source["commit"]}')


if __name__ == '__main__':
    main()

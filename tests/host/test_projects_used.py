#!/usr/bin/env python3
"""Everything in src/libs, every submodule, every pinned tool and the source of every emulator is in docs/90_projects_used.md, with its commit."""
import json
import os
import re
import subprocess

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')


def read(name):
    with open(os.path.join(ROOT, name), encoding='utf-8') as f:
        return f.read()


page = read('docs/90_projects_used.md')
modules = re.findall(r'path = (\S+)\s+url = (\S+?)(?:\.git)?\s', read('.gitmodules'))
assert modules
for path, url in modules:
    assert f'({url})' in page, f'{url} is missing'
for entry in os.scandir(os.path.join(ROOT, 'src', 'libs')):
    assert not entry.is_dir() or f'[{entry.name}]' in page, f'src/libs/{entry.name} is missing'
for commit in re.findall(r'^commit=(\w+)', read('tools/emulator/setup.sh'), re.M):
    assert commit in page, f'tools/emulator/setup.sh uses {commit}'
for source in json.loads(read('tools/emulators/sources.json')).values():
    assert f'({source["url"]})' in page and source['commit'] in page, f'{source["title"]} is missing or at another commit'

index = subprocess.run(['git', '-C', ROOT, 'ls-files', '-s', '--', *(path for path, _ in modules)], capture_output=True, text=True, check=False)
if index.returncode:
    print('Not in Git, so the commits of the submodules were not checked')
for commit, path in re.findall(r'^160000 (\w+) 0\t(.+)$', index.stdout, re.M):
    assert commit in page, f'{path} is at {commit}'
    if path == 'libdragon':
        assert commit in read('tools/emulators/sources.json'), 'The emulators are built with another libdragon'

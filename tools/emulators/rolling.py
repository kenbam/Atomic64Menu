#!/usr/bin/env python3
"""Puts a tested build of one of our emulators on its GitHub page, in place of the one before: rolling.py NAME FILE [NOTES]

NAME as in sources.json, whose commit FILE has to be built from. NOTES says what is new, as Markdown.
The release always has the tag "latest-build", so the links to it stay the same. With DRY=1 it only shows the texts.
"""
import base64
import hashlib
import json
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
OURS = 'https://github.com/kenbam/'
MENU = OURS + 'Atomic64Menu'
TAG = 'latest-build'
LINE = '=' * 100


def gh(*command, may_fail=False):
    done = subprocess.run(['gh', *command], capture_output=True, text=True, encoding='utf-8', check=False)
    if done.returncode and not may_fail:
        sys.exit(f'gh {command[0]} {command[1]}: {done.stderr.strip()}')
    return done.stdout if done.returncode == 0 else None


def file_at(url, commit, path):
    answer = json.loads(gh('api', f'repos/{url.removeprefix("https://github.com/")}/contents/{path}?ref={commit}'))
    return base64.b64decode(answer['content']).decode('utf-8').replace('\r\n', '\n').strip('\n')


def licenses(source, rdk):
    parts = [(title, file_at(source['url'], source['commit'], path))
             for title, path in {source['title']: source['text'], **source.get('more texts', {})}.items()]
    parts.append((rdk['title'].split(',')[0], file_at(rdk['url'], rdk['commit'], rdk['text'])))
    text = ''.join(f'{LINE}\n{title}: license\n{LINE}\n\n{words}\n\n' for title, words in parts)
    with open(os.path.join(HERE, '..', '..', 'docs', 'licenses.txt'), encoding='utf-8') as f:
        others = f.read().split(LINE + '\n')
    for heading, words in zip(others[1::2], others[2::2]):
        if heading.startswith(('FatFs', 'newlib')):
            text += f'{LINE}\n{heading}{LINE}\n{words}'
    return text


def main():
    if len(sys.argv) not in (3, 4):
        sys.exit(__doc__)
    name, path, news = sys.argv[1], sys.argv[2], sys.argv[3] if len(sys.argv) == 4 else ''
    with open(os.path.join(HERE, 'sources.json'), encoding='utf-8') as f:
        sources = json.load(f)
    source = sources[name]
    if not source['url'].startswith(OURS) or 'file' not in source:
        sys.exit(f'{name} is not one of our emulators')
    if os.path.basename(path) != source['file']:
        sys.exit(f'The file has to be called {source["file"]}, as the menu looks for it')
    with open(path, 'rb') as f:
        checksum = hashlib.sha256(f.read()).hexdigest()
    repo, commit = source['url'].removeprefix('https://github.com/'), source['commit']
    branch = json.loads(gh('api', f'repos/{repo}'))['default_branch']
    if json.loads(gh('api', f'repos/{repo}/compare/{commit}...{branch}'))['status'] not in ('identical', 'ahead'):
        sys.exit(f'{commit} is not in {branch} of {repo}. Push it first.')

    notes = f"""{news.strip()}

**How to use it:** copy `{source['file']}` to the folder `menu/emulators` of the SD card and start a game from [Atomic64Menu]({MENU}). \
The menu's own download has it too, but not always the newest one. No games are included.

This download is replaced with every tested build. It is made from commit {commit} of {source['date']}. The source at that commit is below.

SHA-256: `{checksum}`

By {source['author']}. License: {source['license']}, all texts are in `licenses.txt`.
""".lstrip()
    texts = licenses(source, sources['rdk'])
    if os.environ.get('DRY'):
        print(notes, f'licenses.txt: {len(texts)} characters', sep='\n')
        return
    with tempfile.TemporaryDirectory() as folder:
        for file, words in (('licenses.txt', texts), ('notes.md', notes)):
            with open(os.path.join(folder, file), 'w', encoding='utf-8', newline='\n') as f:
                f.write(words)
        gh('release', 'delete', TAG, '-R', repo, '--cleanup-tag', '-y', may_fail=True)
        print(gh('release', 'create', TAG, path, os.path.join(folder, 'licenses.txt'), '-R', repo, '--target', commit,
                 '--title', f'{source["title"]}, latest build', '--notes-file', os.path.join(folder, 'notes.md')).strip())


if __name__ == '__main__':
    main()

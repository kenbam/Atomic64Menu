#!/usr/bin/env python3
"""Says if one of our emulator forks has changes on GitHub that the package doesn't have yet: check_forks.py

Only reads. Exits with 1 if a fork is ahead with more than documentation, or the commit of the package isn't in it.
"""
import json
import os
import sys
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
OURS = 'https://github.com/kenbam/'
API = 'https://api.github.com/repos/kenbam/'


def ask(path):
    request = urllib.request.Request(API + path, headers={'Accept': 'application/vnd.github+json', 'User-Agent': 'check_forks'})
    with urllib.request.urlopen(request, timeout=30) as answer:
        return json.load(answer)


def is_text(name):
    return name.startswith('docs/') or name.lower().endswith('.md')


def check(name, source):
    """Returns True if the package is up to date."""
    repo, commit = source['url'][len(OURS):], source['commit']
    branch = ask(repo)['default_branch']
    difference = ask(f'{repo}/compare/{commit}...{branch}')
    if difference['status'] not in ('identical', 'ahead'):
        print(f'{name}: {commit[:9]} is not in {branch} of {repo}')
        return False
    changed = [file['filename'] for file in difference.get('files', []) if not is_text(file['filename'])]
    if changed:
        print(f'{name}: {difference["ahead_by"]} commits behind {branch} of {repo}, {len(changed)} files changed')
        return False
    print(f'{name}: up to date with {branch} of {repo}')
    return True


def main():
    with open(os.path.join(HERE, 'sources.json'), encoding='utf-8') as f:
        sources = json.load(f)
    results = [check(name, source) for name, source in sources.items() if source['url'].startswith(OURS)]
    sys.exit(0 if results and all(results) else 1)


if __name__ == '__main__':
    main()

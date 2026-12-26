"""Files from the internet with a known size and SHA-256. Anything else that comes is deleted."""
import hashlib
import os
import urllib.request


class DownloadError(Exception):
    """What to tell the user."""


def is_right(path, size, sha256):
    if not os.path.isfile(path) or os.path.getsize(path) != size:
        return False
    digest = hashlib.sha256()
    with open(path, 'rb') as f:
        while part := f.read(1 << 20):
            digest.update(part)
    return digest.hexdigest() == sha256


def fetch(url, path, size, sha256, progress):
    """Leaves a file alone that is right already. Calls progress with the number of bytes so far."""
    if is_right(path, size, sha256):
        return
    os.makedirs(os.path.dirname(path), exist_ok=True)
    name = os.path.basename(path)
    try:
        with urllib.request.urlopen(url, timeout=60) as source, open(path + '.part', 'wb') as target:
            left = size + 1
            while part := source.read(min(left, 1 << 18)):
                left -= len(part)
                target.write(part)
                progress(size + 1 - left)
    except OSError as error:
        raise DownloadError(f'{name} could not be downloaded ({error}).\nRun this again to try once more, or download it with your browser and '
                            f'put it in {os.path.dirname(path)}:\n{url}') from error
    if not is_right(path + '.part', size, sha256):
        os.remove(path + '.part')
        raise DownloadError(f'The download of {name} was not complete, or is not the expected file. It was not used.\nRun this again to try once more.')
    os.replace(path + '.part', path)

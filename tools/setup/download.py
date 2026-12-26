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
    folder, name = os.path.split(path)
    try:
        os.makedirs(folder, exist_ok=True)
        with urllib.request.urlopen(url, timeout=60) as source, open(path + '.part', 'wb') as target:
            left = size + 1
            while part := source.read(min(left, 1 << 18)):
                left -= len(part)
                target.write(part)
                progress(size + 1 - left)
        if is_right(path + '.part', size, sha256):
            os.replace(path + '.part', path)
            return
        os.remove(path + '.part')
    except OSError as error:
        raise DownloadError(f'{name} could not be downloaded to {folder} ({error}).\nRun this again to try once more, or download it with your browser and '
                            f'put it there:\n{url}') from error
    raise DownloadError(f'The download of {name} was not complete, or is not the expected file. It was not used.\nRun this again to try once more.')

"""Writes files so that losing power or pulling the card leaves the old or the new one."""
import contextlib
import os


def save_file(path, data):
    try:
        with open(path + '.tmp', 'wb') as f:
            f.write(data)
            f.flush()
            os.fsync(f.fileno())
        os.replace(path + '.tmp', path)
    except BaseException:       # Also Ctrl+C
        with contextlib.suppress(OSError):
            os.remove(path + '.tmp')
        raise
    sync_folder(os.path.dirname(os.path.abspath(path)))


def sync_folder(folder):
    """Windows writes folders by itself and has no call for it."""
    if os.name != 'nt':
        handle = os.open(folder, os.O_RDONLY)
        try:
            os.fsync(handle)
        except OSError:     # Not every file system can
            pass
        finally:
            os.close(handle)

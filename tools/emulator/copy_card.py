#!/usr/bin/env python3
"""copy_card.py DRIVE IMAGE: copies what the menu reads from an SD card to an image, on Windows.

The card is only read. The image has the same layout as the card, including fragmentation. It holds
all folders, everything in /menu, and saves. Of other files, such as ROMs, only the first cluster is
copied, so this is not a backup. Example: copy_card.py D: B:/card.img
"""
import struct
import sys

PARTITION_START = 4 * 1024 * 1024
FULL_FOLDERS = ('/menu/', '/saves/', '/cpak_saves/')
FULL_TYPES = ('.m3u', '.m3u8', '.txt', '.ini', '.png', '.sav', '.atomic')
MAX_RUN = 32


class Card:
    def __init__(self, drive, image):
        self.device = open(rf'\\.\{drive}', 'rb', buffering=0)
        boot = self.device.read(512)
        sector, sectors_per_cluster, reserved, fats = struct.unpack_from('<HBHB', boot, 11)
        sectors, fat_sectors = struct.unpack_from('<II', boot, 32)
        self.root = struct.unpack_from('<I', boot, 44)[0]
        self.cluster_size = sector * sectors_per_cluster
        self.data_start = (reserved + fats * fat_sectors) * sector
        self.errors = 0

        self.image = open(image, 'xb')
        mbr = bytearray(512)
        mbr[450] = 0x0C
        struct.pack_into('<II', mbr, 454, PARTITION_START // 512, sectors * sector // 512)
        mbr[510:] = b'\x55\xAA'
        self.image.write(mbr)

        for start in range(0, self.data_start, 1 << 20):
            self.copy(start, min(1 << 20, self.data_start - start))
        fat = self.read(reserved * sector, fat_sectors * sector)
        self.next_cluster = [n & 0x0FFFFFFF for n in struct.unpack(f'<{len(fat) // 4}I', fat)]
        self.image.truncate(PARTITION_START + sectors * sector)

    def read(self, start, size):
        self.device.seek(start)
        data = b''
        try:
            while len(data) < size:
                part = self.device.read(size - len(data))
                if not part:
                    break
                data += part
        except OSError as error:
            self.errors += 1
            print(f'read error at {start}: {error}', flush=True)
        return data.ljust(size, b'\0')

    def copy(self, start, size):
        data = self.read(start, size)
        self.image.seek(PARTITION_START + start)
        self.image.write(data)
        return data

    def chain(self, cluster, limit=None):
        """Returns the clusters of a file or folder."""
        clusters = []
        seen = set()
        while 2 <= cluster < 0x0FFFFFF7 and cluster not in seen and len(clusters) != limit:
            seen.add(cluster)
            clusters.append(cluster)
            cluster = self.next_cluster[cluster]
        return clusters

    def copy_clusters(self, clusters):
        i = 0
        while i < len(clusters):
            n = 1
            while n < MAX_RUN and i + n < len(clusters) and clusters[i + n] == clusters[i] + n:
                n += 1
            yield self.copy(self.data_start + (clusters[i] - 2) * self.cluster_size, n * self.cluster_size)
            i += n

    def list_folder(self, cluster):
        """Copies a folder and yields (name, is_folder, first cluster, size) for its entries."""
        data = b''.join(self.copy_clusters(self.chain(cluster)))
        long_name = ''
        for entry in struct.iter_unpack('32s', data):
            entry = entry[0]
            attributes = entry[11]
            if entry[0] == 0:
                return
            if entry[0] == 0xE5:
                long_name = ''
            elif attributes == 0x0F:
                part = (entry[1:11] + entry[14:26] + entry[28:32]).decode('utf-16le', 'replace')
                long_name = part.split('\0')[0].rstrip('\uffff') + long_name
            else:
                short_name = entry[:8].decode('cp437').rstrip() + '.' + entry[8:11].decode('cp437').rstrip()
                name = long_name or short_name.rstrip('.')
                long_name = ''
                if entry[0] != ord('.') and not attributes & 0x08:
                    high, low, size = struct.unpack_from('<H4xHI', entry, 20)
                    yield name, bool(attributes & 0x10), high << 16 | low, size

    def list_files(self):
        folders = [('', self.root)]
        while folders:
            path, cluster = folders.pop()
            for name, is_folder, first, size in self.list_folder(cluster):
                if is_folder:
                    folders.append((f'{path}/{name}', first))
                else:
                    yield f'{path}/{name}', first, size


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    card = Card(sys.argv[1], sys.argv[2])
    wanted = set()
    for path, first, size in card.list_files():
        clusters = card.chain(first)
        if len(clusters) != -(-size // card.cluster_size):
            print(f'damaged: {path}, {size} bytes in {len(clusters)} clusters', flush=True)
        name = path.lower()
        whole = name.startswith(FULL_FOLDERS) or name.endswith(FULL_TYPES)
        wanted.update(clusters if whole else clusters[:1])
    total = len(wanted) * card.cluster_size >> 20
    print(f'copying {total} MB', flush=True)
    copied = shown = 0
    for data in card.copy_clusters(sorted(wanted)):
        copied += len(data)
        if copied - shown >= 500 << 20:
            shown = copied
            print(f'{copied >> 20} of {total} MB', flush=True)
    card.image.close()
    print(f'done, {card.errors} read errors')


if __name__ == '__main__':
    main()

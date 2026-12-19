"""Stage the upstream example suite with Numidium filenames and matching TES3 master names."""

import struct
import sys
from pathlib import Path


def stage(source, destination):
    data = bytearray(source.read_bytes())
    if data[:4] != b'TES3':
        raise ValueError(f'Expected a TES3 file at {source}. Check Git LFS.')

    # Only change MAST subrecords. Preserve their size and the offsets of all following records.
    end = 16 + struct.unpack_from('<I', data, 4)[0]
    offset = 16
    while offset < end:
        tag, size = struct.unpack_from('<4sI', data, offset)
        offset += 8
        if offset + size > end or end > len(data):
            raise ValueError(f'Invalid TES3 header in {source}')
        if tag == b'MAST':
            name = data[offset:offset + size].rstrip(b'\0')
            stem, _, extension = name.rpartition(b'.')
            if extension.lower() in (b'omwgame', b'omwaddon'):
                new_name = stem + b'.n' + extension[3:].lower()
                data[offset:offset + size] = new_name.ljust(size, b'\0')
        offset += size

    destination.write_bytes(data)


if __name__ == '__main__':
    suite, output = map(Path, sys.argv[1:])
    output.mkdir(parents=True, exist_ok=True)
    for source in suite.glob('*/data/*'):
        if source.suffix in ('.omwaddon', '.omwgame'):
            stage(source, output / source.name.replace('.omw', '.n'))

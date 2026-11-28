#!/usr/bin/env python3
"""Build a deterministic newc Linux smoke-test initramfs without host cpio."""
import argparse
from pathlib import Path
import stat


def archive(init):
    output = bytearray()
    def entry(name, mode, data=b'', major=0, minor=0):
        encoded = name.encode()+b'\0'
        fields = (1, mode, 0, 0, 1, 0, len(data), 0, 0, major, minor, len(encoded), 0)
        output.extend(b'070701'+''.join(f'{n:08x}' for n in fields).encode()+encoded)
        output.extend(b'\0'*(-len(output) % 4))
        output.extend(data)
        output.extend(b'\0'*(-len(output) % 4))
    entry('dev', stat.S_IFDIR | 0o755)
    entry('dev/console', stat.S_IFCHR | 0o600, major=5, minor=1)
    entry('init', stat.S_IFREG | 0o755, init)
    entry('TRAILER!!!', 0)
    output.extend(b'\0'*(-len(output) % 512))
    return output


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('init', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    args.output.write_bytes(archive(args.init.read_bytes()))

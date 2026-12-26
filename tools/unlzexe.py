#!/usr/bin/env python3
"""Unpack the original executables, with the header they had before they were packed.

    tools/unlzexe.py [--any] PACKED UNPACKED

The game's programs are packed with LZEXE 0.91. The usual unpackers get the
program itself right, but not all of its header, because LZEXE doesn't keep it:

  relocation table  LINK puts it at 0x1e, after a word that is always 1. The
                    overlays, which were never packed, show this too.
  relocation order  LINK keeps the order of the object files, LZEXE sorts by
                    address. Assembly modules run upwards, but the C compiler
                    lists each block of code backwards. The packed file doesn't
                    tell where these blocks are, so ORDER has them. They are
                    taken from the rebuild, so that they match says nothing.
  checksum          Makes the sum of all words in the file 0xffff.

The rest comes from the packed file alone. Other files packed with LZEXE 0.91
need --any, and get their relocations sorted by address.
"""
import argparse
import hashlib
import struct
import sys

PARAGRAPH = 16
PAGE = 512
RELOCATION_TABLE = 0x1e

# By the MD5 of the packed file. Each segment is followed by the lengths of its
# next blocks of relocations, which are negative if they run backwards.
ORDER = {
    # start.exe
    '320bc386921add664e4c18e86c9d6f90': '''
        0: -14 -11 -2 -2 -7 1 -2 -3 -3 1 -2 -6 -4 1 -9 3 -2 -2 9 -10 -3 -8 39
        6b9: 1  0: 2  6b9: 1''',
    # end.exe
    'f1401198c3a5b951dad0387ee3f73e7d': '''
        0: -11 -6 2 -2 -2 40 -10 -3 -7 -2 -10 -4 -2 2 -6 4 -8 1 -2 -15 -2
        584: 1  0: 2  584: 1''',
    # egame.exe
    '9466f65ef34ede3e3533db42ab5b06dc': '''
        0: -7  28bf: 1  0: -6 -6 -4 1 -3 -3 3 -6 -5 1 -3 1  f88: 4  0: 1 -7 -8
        f88: 6  0: -3 1  f88: 37  0: 10  11a7: 49  1274: 1  0: 1 -4 3  28bf: 1
        0: -9 -6 -2 -2 1 -2 -4 -2 -2 -3 -12 -2 -2 2 -4 -3 -3  28bf: 1
        0: -4 -3 35  228f: 1  0: 2  228f: 1''',
}


class Bits:
    """Bytes and single bits, which LZEXE mixes. The bits come from words that are read ahead."""

    def __init__(self, data, pos):
        self.data, self.pos = data, pos
        self.load()

    def load(self):
        self.word, self.left = self.byte() | self.byte() << 8, 16

    def byte(self):
        self.pos += 1
        return self.data[self.pos - 1]

    def bit(self):
        bit = self.word & 1
        self.word >>= 1
        self.left -= 1
        if not self.left:
            self.load()
        return bit


def decompress(data, pos):
    bits, out = Bits(data, pos), bytearray()
    while True:
        if bits.bit():
            out.append(bits.byte())
            continue
        if bits.bit():
            low, high = bits.byte(), bits.byte()
            distance = 0x2000 - (low | (high & 0xf8) << 5)
            length = (high & 7) + 2
            if length == 2:
                length = bits.byte() + 1
                if length == 1:
                    return bytes(out)
                if length == 2:  # only tells the unpacker to adjust its segments
                    continue
        else:
            length = bits.bit() << 1
            length = (length | bits.bit()) + 2
            distance = 0x100 - bits.byte()
        if distance > len(out):
            raise ValueError('the compressed data is damaged')
        for _ in range(length):
            out.append(out[-distance])


def read_relocations(data, pos):
    """Addresses in the load image, which are stored as distances."""
    address, relocations = 0, []
    while True:
        distance = data[pos]
        pos += 1
        if not distance:
            distance = struct.unpack_from('<H', data, pos)[0]
            pos += 2
            if distance == 0:
                address += 0xfff0
                continue
            if distance == 1:
                return relocations
        address += distance
        relocations.append(address)


def sort_like_linker(addresses, order):
    """The relocations as (offset, segment), in the order of LINK."""
    blocks = []
    for word in order.split():
        if word.endswith(':'):
            segment = int(word[:-1], 16)
        else:
            blocks.append((segment, int(word)))
    segments = sorted({segment for segment, _ in blocks}, reverse=True)
    left = {segment: [] for segment in segments}
    for address in sorted(addresses):
        segment = next(s for s in segments if s * PARAGRAPH <= address)
        left[segment].append((address - segment * PARAGRAPH, segment))

    relocations = []
    for segment, length in blocks:
        block, left[segment] = left[segment][:abs(length)], left[segment][abs(length):]
        relocations += block if length > 0 else reversed(block)
    if len(relocations) != len(addresses) or any(left.values()):
        raise ValueError('the relocations do not fit the known order')
    return relocations


def checksum(data):
    data += bytes(len(data) % 2)
    return ~sum(word for word, in struct.iter_unpack('<H', data)) & 0xffff


def unpack(data, order):
    header = struct.unpack_from('<14H', data)
    if header[0] != 0x5a4d or data[0x1c:0x20] != b'LZ91':
        raise ValueError('not packed with LZEXE 0.91')
    min_memory, max_memory = header[5:7]
    unpacker = (header[4] + header[11]) * PARAGRAPH
    ip, cs, sp, ss, packed_size, growth, unpacker_size = struct.unpack_from('<7H', data, unpacker)

    image = decompress(data, unpacker - packed_size * PARAGRAPH)
    addresses = read_relocations(data, unpacker + 0x158)
    if order:
        relocations = sort_like_linker(addresses, order)
    else:
        relocations = [(address % PARAGRAPH, address // PARAGRAPH) for address in addresses]

    # LZEXE asked for more memory, for itself
    extra = growth + (unpacker_size + PARAGRAPH - 1) // PARAGRAPH + 9
    min_memory -= extra
    if max_memory != 0xffff:
        max_memory -= extra

    table = b''.join(struct.pack('<HH', *relocation) for relocation in relocations)
    header_size = -(-(RELOCATION_TABLE + len(table)) // PAGE) * PAGE
    size = header_size + len(image)

    def build(check):
        fields = struct.pack('<15H', 0x5a4d, size % PAGE, -(-size // PAGE), len(relocations),
                             header_size // PARAGRAPH, min_memory, max_memory, ss, sp, check, ip, cs,
                             RELOCATION_TABLE, 0, 1)
        return (fields + table).ljust(header_size, b'\0') + image

    return build(checksum(build(0)))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('packed')
    parser.add_argument('unpacked')
    parser.add_argument('--any', action='store_true', help='accept files other than the known originals')
    args = parser.parse_args()

    with open(args.packed, 'rb') as f:
        data = f.read()
    md5 = hashlib.md5(data).hexdigest()
    order = ORDER.get(md5)
    if not order and not args.any:
        print(f'{args.packed}: MD5 {md5} is not one of the known originals, see README.md', file=sys.stderr)
        return 1
    try:
        unpacked = unpack(data, order)
    except (ValueError, IndexError, struct.error) as e:
        print(f'{args.packed}: {e}', file=sys.stderr)
        return 1
    with open(args.unpacked, 'wb') as f:
        f.write(unpacked)
    print(f'{args.unpacked}: {len(unpacked)} bytes, MD5 {hashlib.md5(unpacked).hexdigest()}')
    return 0


if __name__ == '__main__':
    sys.exit(main())

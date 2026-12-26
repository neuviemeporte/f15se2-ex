#!/usr/bin/env python3
"""Measure how far a rebuilt executable is from being byte-identical.

    tools/exact_check.py [-v] [--max-different N] {start,egame,end}

Each routine in map/<exe>.map, including assembly, library and dead code, is
compared with the rebuild and is one of:

  identical   the same bytes
  addresses   the same apart from the addresses of variables and functions,
              which follow once everything is in its original place
  different   anything else: other instructions, or locals in other stack slots
  missing     no public symbol with that name in the rebuild

strict_check.py checks that the addresses belong to the right variables.

Also shows how many routines are at their original address and compares the
load image, the relocations, the data segment and the header. Exits with 1 if
more than --max-different routines are different or missing, or with
--identical if any byte of the files differs. If the original was not unpacked
with unlzexe.py, the header's checksum and the place and order of the relocation
table may differ, because those three come from the program that unpacked it.
"""
import argparse
import collections
import re
import struct
import sys

from strict_check import JUMP_TABLE, LOWEST_ADDRESS, ROOT, Exe, plain

HEADER = ['bytes in last page', 'pages', 'relocations', 'header paragraphs', 'minimum memory',
          'maximum memory', 'ss', 'sp', 'checksum', 'ip', 'cs', 'relocation table']
FROM_UNPACKER = 'checksum', 'relocation table'
LINKER_RELOCATION_TABLE = 0x1e
KINDS = 'identical', 'addresses', 'different', 'missing'

# The 3D assembly uses bp as an index too. No argument is this far from bp.
LOWEST_BP_ADDRESS = 0x100

Routine = collections.namedtuple('Routine', 'name kind ref tgt size')


class Program(Exe):
    def __init__(self, path):
        super().__init__(path)
        with open(path, 'rb') as f:
            data = f.read()
        self.data = data
        self.header = struct.unpack_from('<12H', data, 2)
        count, table = self.header[2], self.header[11]
        self.relocations = {seg * 16 + off for off, seg in struct.iter_unpack('<HH', data[table:table + count * 4])}


def read_original_map(path):
    """Code routines as (name, segment base, start, end), and the address of the data segment."""
    segments, routines, data = {}, [], None
    with open(path) as f:
        for line in f:
            m = re.match(r'(\w+) (CODE|DATA|STACK) ([0-9a-f]+)( default)?', line)
            if m:
                segments[m.group(1)] = m.group(2), int(m.group(3), 16) * 16
                if m.group(4):
                    data = segments[m.group(1)][1]
                continue
            m = re.match(r'(\w+): (\w+) (?:NEAR|FAR) ([0-9a-f]+)-([0-9a-f]+) ', line)
            if m and segments[m.group(2)][0] == 'CODE' and m.group(1) != 'padding':
                routines.append((m.group(1), segments[m.group(2)][1], int(m.group(3), 16), int(m.group(4), 16) + 1))
    return routines, data


def read_link_map(path):
    """Public symbols as (segment base, offset), and the address of the data segment."""
    publics, data = {}, None
    with open(path) as f:
        for line in f:
            m = re.match(r'\s*([0-9A-F]+)H [0-9A-F]+H [0-9A-F]+H NULL\s', line)
            if m:
                data = int(m.group(1), 16)
            m = re.match(r'\s*([0-9A-F]{4}):([0-9A-F]{4})\s+(\w+)\s*$', line)
            if m:
                publics.setdefault(m.group(3), (int(m.group(1), 16) * 16, int(m.group(2), 16)))
    return publics, data


def find_public(name, publics):
    """C and library names have one more underscore than in some of the original maps, and case may differ."""
    exact = publics.get(name) or publics.get('_' + name)
    if exact:
        return exact
    similar = {addr for public, addr in publics.items() if plain(public) == plain(name)}
    return similar.pop() if len(similar) == 1 else None


def same_but_addresses(ref, rbase, rstart, tgt, tbase, tstart, size):
    rcode = ref.image[rbase + rstart:rbase + rstart + size]
    tcode = tgt.image[tbase + tstart:tbase + tstart + size]
    rinsns, tinsns = ref.disassemble(rbase, rstart, rstart + size), tgt.disassemble(tbase, tstart, tstart + size)
    if [i.addr - rstart for i in rinsns] != [i.addr - tstart for i in tinsns]:
        return False
    ends = [i.addr - rstart for i in rinsns[1:]] + [size]
    for r, t, end in zip(rinsns, tinsns, ends):
        start = r.addr - rstart
        rbytes, tbytes = rcode[start:end], tcode[start:end]
        if rbytes == tbytes:
            continue
        if r.shape != t.shape:
            return False
        if r.shape == 'call far':
            rbytes, tbytes = rbytes[:-4], tbytes[:-4]
        elif r.target is not None:
            # objdump prints targets relative to the image, not to the segment
            inside = [0 <= i.target - base - first < size
                      for i, base, first in ((r, rbase, rstart), (t, tbase, tstart))]
            if any(inside):
                return False
            rbytes, tbytes = rbytes[:-2], tbytes[:-2]
        for (kind, rv), (_, tv) in zip(r.operands, t.operands):
            if rv != tv:
                lowest = LOWEST_BP_ADDRESS if kind == 'arg' else LOWEST_ADDRESS
                if kind == 'local' or min(rv, tv) < lowest:
                    return False
                rbytes = rbytes.replace(struct.pack('<H', rv), struct.pack('<H', tv), 1)
        # jump tables follow the last instruction before them
        length = 5 if JUMP_TABLE.match(r.text) else end - start
        if rbytes[:length] != tbytes[:length]:
            return False
    return True


def compare_routine(ref, tgt, routine, publics):
    name, base, start, end = routine
    size = end - start
    public = find_public(name, publics)
    if not public:
        return Routine(name, 'missing', base + start, None, size)
    tbase, tstart = public
    if ref.image[base + start:base + end] == tgt.image[tbase + tstart:tbase + tstart + size]:
        kind = 'identical'
    elif same_but_addresses(ref, base, start, tgt, tbase, tstart, size):
        kind = 'addresses'
    else:
        kind = 'different'
    return Routine(name, kind, base + start, tbase + tstart, size)


def compare_bytes(ref, tgt):
    """Offset of the first difference, or None, and the number of equal bytes."""
    same = [a == b for a, b in zip(ref, tgt)]
    first = same.index(False) if False in same else None if len(ref) == len(tgt) else len(same)
    return first, sum(same)


def show_bytes(title, ref, tgt):
    """Whether they are the same."""
    first, same = compare_bytes(ref, tgt)
    if first is None:
        print(f'  {title}: identical, {len(ref)} bytes')
    else:
        print(f'  {title}: {len(ref)} bytes, {len(tgt)} in the rebuild, {same} equal, first difference at {first:#x}')
    return first is None


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('exe', choices=['start', 'egame', 'end'])
    parser.add_argument('-v', '--verbose', action='store_true', help='list every routine and the header')
    parser.add_argument('--max-different', type=int, metavar='N', help='how many routines may be different or missing')
    parser.add_argument('--identical', action='store_true', help='fail if the files differ')
    args = parser.parse_args()

    ref, tgt = Program(f'{ROOT}/bin/{args.exe}.exe'), Program(f'{ROOT}/build/{args.exe}.exe')
    routines, ref_data = read_original_map(f'{ROOT}/map/{args.exe}.map')
    publics, tgt_data = read_link_map(f'{ROOT}/build/{args.exe}.map')
    results = sorted((compare_routine(ref, tgt, r, publics) for r in routines), key=lambda r: r.ref)

    if args.verbose:
        for r in results:
            moved = '' if r.tgt is None else 'in place' if r.tgt == r.ref else f'moved {r.tgt - r.ref:+#x}'
            print(f'  {r.ref:05x} {r.size:5} {r.kind:9} {r.name} {moved}'.rstrip())
        for title, r, t in zip(HEADER, ref.header, tgt.header):
            print(f'  header, {title}: {r:#x}' + ('' if r == t else f', {t:#x} in the rebuild'))

    print(f'{args.exe}: ' + ', '.join(
        f'{sum(r.kind == k for r in results)} {k} ({sum(r.size for r in results if r.kind == k)} bytes)' for k in KINDS))
    print(f'  routines at their original address: {sum(r.ref == r.tgt for r in results)} of {len(results)}')
    same_image = show_bytes('load image', ref.image, tgt.image)
    show_bytes('data segment', ref.image[ref_data:], tgt.image[tgt_data:])
    print(f'  relocations: {len(ref.relocations)}, {len(tgt.relocations)} in the rebuild, '
          f'{len(ref.relocations & tgt.relocations)} equal')
    original_header = ref.header[HEADER.index('relocation table')] == LINKER_RELOCATION_TABLE
    if original_header:
        same_file = show_bytes('whole file', ref.data, tgt.data)
    else:
        same_file = True
        print('  whole file: not compared, the original was not unpacked with tools/unlzexe.py')

    wrong = sum(r.kind in ('different', 'missing') for r in results)
    if args.max_different is not None and wrong > args.max_different:
        print(f'expected at most {args.max_different} routines that are different or missing, found {wrong}')
        return 1
    if args.identical:
        fields = [title for title, r, t in zip(HEADER, ref.header, tgt.header) if r != t and (original_header or title not in FROM_UNPACKER)]
        for title in fields:
            print(f'header differs in {title}')
        if not same_file or not same_image or ref.relocations != tgt.relocations or fields:
            print('expected an identical executable')
            return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())

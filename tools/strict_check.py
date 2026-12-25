#!/usr/bin/env python3
"""Find code that uses the wrong variable, which mzdiff --loose lets through.

    tools/strict_check.py [-v] [--max-moved N] {start,egame,end}

The data and stack layout of the rebuild differ from the original, so addresses
can't be compared directly. They must still map one-to-one: if one original
address turns into two different ones in the rebuild, or two into one, the C
code uses the wrong variable somewhere. Each C function in map/<exe>.map is
lined up with its rebuilt version and checked for:

  - instructions that exist on only one side
  - jumps that lead to different places
  - constants and struct offsets that differ
  - globals, including addresses used as constants, that don't map one-to-one
  - calls to a different function
  - locals that don't map one-to-one, and arguments at a different offset

It also counts the functions whose locals are all in their original stack slots.
Exits with 1 on any difference, or if more than --max-moved have moved locals.
"""
import argparse
import collections
import difflib
import os
import re
import struct
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# Differing values below this can't be addresses of variables.
LOWEST_ADDRESS = 0x40

INSN = re.compile(r'^\s*([0-9a-f]+):\t[0-9a-f ]+\t(.*)$')
FAR_TARGET = re.compile(r'^(?:call|jmp)\s+0x([0-9a-f]+):0x([0-9a-f]+)$')
NEAR_TARGET = re.compile(r'^(call|j\w+|loop\w*)\s+0x([0-9a-f]+)$')
JUMP_TABLE = re.compile(r'^jmp\s+(?:WORD PTR )?cs:\[(?:bx|si|di)([+-]0x[0-9a-f]+)\]')
OPERAND = re.compile(r'\[([a-z+]+)([+-]0x[0-9a-f]+)?\]|\b([c-gs]s):0x([0-9a-f]+)|(?<![\w:])(-?0x[0-9a-f]+)')

Insn = collections.namedtuple('Insn', 'addr text shape operands target')


class Exe:
    def __init__(self, path):
        with open(path, 'rb') as f:
            data = f.read()
        self.image = data[struct.unpack_from('<H', data, 8)[0] * 16:]
        self.tmp = tempfile.NamedTemporaryFile(suffix='.bin')
        self.tmp.write(self.image)
        self.tmp.flush()

    def objdump(self, start, end):
        out = subprocess.run(
            ['objdump', '-D', '-z', '-b', 'binary', '-m', 'i8086', '-M', 'intel', '-w',
             f'--start-address={start}', f'--stop-address={end}', self.tmp.name],
            check=True, capture_output=True, text=True).stdout
        for line in out.splitlines():
            m = INSN.match(line)
            if m:
                yield int(m.group(1), 16), re.sub(r'\s+', ' ', m.group(2).split('#')[0]).strip()

    def disassemble(self, base, start, end):
        """Decode [start, end) of the segment at base, skipping jump tables."""
        insns, tables = [], []
        pos = base + start
        end += base
        while pos < end:
            for addr, text in self.objdump(pos, end):
                table = next((t for t in tables if t[0] <= addr < t[1]), None)
                if table:
                    pos = table[1]
                    break
                insns.append(decode(addr - base, text))
                m = JUMP_TABLE.match(text)
                if m:
                    first = base + (int(m.group(1), 16) & 0xffff)
                    tables.append((first, self.table_end(base, first, end, insns)))
            else:
                break
        return insns

    def table_end(self, base, first, end, insns):
        """A jump table ends at the closest code that it, or a jump before it, leads to."""
        targets = [base + i.target for i in insns if isinstance(i.target, int)]
        pos, limit = first, min([t for t in targets if t > first] + [end])
        while pos + 2 <= limit:
            target = base + struct.unpack_from('<H', self.image, pos)[0]
            if not target < end:
                break
            if target > pos:
                limit = min(limit, target)
            pos += 2
        return pos


def decode(addr, text):
    """Split an instruction into its shape and the values that may move."""
    m = FAR_TARGET.match(text)
    if m:
        return Insn(addr, text, 'call far', [], (int(m.group(1), 16), int(m.group(2), 16)))
    m = NEAR_TARGET.match(text)
    if m:
        return Insn(addr, text, m.group(1), [], int(m.group(2), 16))
    operands = []

    def replace(m):
        regs, disp, seg, direct, imm = m.groups()
        if regs:
            value = int(disp or '0', 16)
            if regs.startswith('bp'):
                operands.append(('local' if value < 0 else 'arg', value))
                return f'[{regs}{"-" if value < 0 else "+"}N]'
            operands.append(('offset', value & 0xffff))
            return f'[{regs}+N]'
        if direct:
            operands.append(('address', int(direct, 16)))
            return f'{seg}:N'
        operands.append(('constant', int(imm, 16) & 0xffff))
        return 'N'

    shape = OPERAND.sub(replace, text)
    if shape == 'sub sp,N':
        operands = []  # frame size, follows from the locals
    return Insn(addr, text, shape, operands, None)


def frame_size(insns):
    return next((int(i.text.split(',')[1], 16) for i in insns[:4] if i.shape == 'sub sp,N'), 0)


def plain(name):
    """Library names are spelled differently in the two maps."""
    return name.lstrip('_').lower()


def read_routines(path):
    """Routines ported to C, as (name, segment base, start, end), and the names of all routines."""
    segments, routines, names = {}, [], {}
    with open(path) as f:
        for line in f:
            m = re.match(r'(\w+) (?:CODE|DATA|STACK) ([0-9a-f]+)', line)
            if m:
                segments[m.group(1)] = int(m.group(2), 16)
                continue
            m = re.match(r'(\w+): (\w+) (?:NEAR|FAR) ([0-9a-f]+)-([0-9a-f]+) (.*)', line)
            if m:
                name, seg, start, end = m.group(1), segments[m.group(2)], int(m.group(3), 16), int(m.group(4), 16)
                names[seg * 16, start] = name
                if m.group(5).endswith(' complete'):
                    routines.append((name, seg, start, end + 1))
    return routines, names


def read_publics(path):
    publics = {}
    with open(path) as f:
        for line in f:
            m = re.match(r'\s*([0-9A-F]{4}):([0-9A-F]{4})\s+_(\w+)\s*$', line)
            if m:
                publics[m.group(3)] = int(m.group(1), 16), int(m.group(2), 16)
    return publics


class Mapping:
    """Pairs of original and rebuilt values, which should be one-to-one."""

    def __init__(self):
        self.pairs = collections.defaultdict(list)

    def add(self, ref, tgt, where):
        self.pairs[ref, tgt].append(where)

    def conflicts(self):
        """Groups of pairs that share a value on either side."""
        for side in 0, 1:
            groups = collections.defaultdict(list)
            for pair in self.pairs:
                groups[pair[side]].append(pair)
            for value, pairs in sorted(groups.items()):
                if len(pairs) > 1:
                    yield side, value, sorted(pairs, key=lambda p: -len(self.pairs[p]))


class Checker:
    def __init__(self, exe):
        self.ref = Exe(f'{ROOT}/bin/{exe}.exe')
        self.tgt = Exe(f'{ROOT}/build/{exe}.exe')
        self.routines, self.names = read_routines(f'{ROOT}/map/{exe}.map')
        self.publics = read_publics(f'{ROOT}/build/{exe}.map')
        self.public_names = collections.defaultdict(list)
        for name, addr in self.publics.items():
            self.public_names[addr].append(name)
        self.starts = sorted(set(self.publics.values()))
        self.globals, self.calls = Mapping(), Mapping()
        self.problems = []
        self.same_slots, self.moved_slots = [], []
        self.local_pairs, self.frames = {}, {}

    def problem(self, where, text):
        self.problems.append(f'{where}: {text}')

    def run(self):
        for name, seg, start, end in self.routines:
            if name not in self.publics:
                self.problem(name, 'not in the rebuild')
                continue
            tseg, tstart = self.publics[name]
            tend = next((o for s, o in self.starts if s == tseg and o > tstart), tstart + (end - start) + 64)
            ref = self.ref.disassemble(seg * 16, start, end)
            tgt = self.tgt.disassemble(tseg * 16, tstart, tend)
            self.compare(name, seg, tseg, ref, tgt)
        for title, mapping in ('global', self.globals), ('function', self.calls):
            for side, value, pairs in mapping.conflicts():
                parts = [f'{self.show(p[1 - side])} in {", ".join(sorted(set(mapping.pairs[p]))[:3])}'
                         f' ({len(mapping.pairs[p])}x)' for p in pairs]
                self.problem(f'{title} {self.show(value)} in the {("original", "rebuild")[side]}',
                             'is ' + '; '.join(parts))

    def compare_call(self, ref, tgt, where):
        ref_name, tgt_names = self.names.get(ref), self.public_names.get(tgt)
        if ref_name and tgt_names and plain(ref_name) not in map(plain, tgt_names):
            self.problem(where, f'calls {tgt_names[0]} instead of {ref_name}')
        self.calls.add(ref_name or '%05x' % sum(ref), tgt_names[0] if tgt_names else '%04x:%04x' % tgt, where)

    @staticmethod
    def show(value):
        return value if isinstance(value, str) else f'{value:#x}'

    def compare(self, name, seg, tseg, ref, tgt):
        matcher = difflib.SequenceMatcher(None, [i.shape for i in ref], [i.shape for i in tgt], autojunk=False)
        jumps = {i.target for i in tgt}
        aligned, pairs = {}, []
        for op, r0, r1, t0, t1 in matcher.get_opcodes():
            if op == 'equal':
                for r, t in zip(ref[r0:r1], tgt[t0:t1]):
                    aligned[r.addr] = t.addr
                    pairs.append((r, t))
                continue
            if r0 == len(ref) and ref[-1].text == 'ret' and not jumps.intersection(i.addr for i in tgt[t0:]):
                continue  # padding or data before the next object file
            for side, insns in ('original', ref[r0:r1]), ('rebuild', tgt[t0:t1]):
                for i in insns:
                    self.problem(name, f'only in the {side}: {i.addr:04x} {i.text}')

        local = Mapping()
        for r, t in pairs:
            where = f'{name}+{r.addr - ref[0].addr:#x}'
            if r.shape == 'call far':
                self.compare_call((r.target[0] * 16, r.target[1]), t.target, where)
            elif r.shape == 'call':
                self.compare_call((seg * 16, r.target), (tseg, t.target), where)
            elif r.target is not None:
                if aligned.get(r.target) != t.target:
                    self.problem(where, f'jump goes elsewhere: {r.text} / {t.text}')
            for (kind, rv), (_, tv) in zip(r.operands, t.operands):
                if kind == 'local':
                    local.add(rv, tv, where)
                elif kind == 'address':
                    self.globals.add(rv, tv, where)
                elif rv == tv or JUMP_TABLE.match(r.text):
                    continue
                elif kind == 'arg' or min(rv, tv) < LOWEST_ADDRESS:
                    self.problem(where, f'different value: {r.text} / {t.text}')
                else:
                    self.globals.add(rv, tv, where)
        for side, value, clash in local.conflicts():
            self.problem(name, f'local bp{value:+#x} in the {("original", "rebuild")[side]} is ' + '; '.join(
                f'bp{p[1 - side]:+#x} at {", ".join(local.pairs[p][:3])}' for p in clash))
        self.local_pairs[name] = set(local.pairs)
        self.frames[name] = frame_size(ref), frame_size(tgt)
        if local.pairs:
            (self.same_slots if all(r == t for r, t in local.pairs) else self.moved_slots).append(name)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('exe', choices=['start', 'egame', 'end'])
    parser.add_argument('-v', '--verbose', action='store_true', help='list functions with moved locals')
    parser.add_argument('--max-moved', type=int, metavar='N',
                        help='how many functions may have locals in different slots')
    args = parser.parse_args()

    check = Checker(args.exe)
    check.run()
    for line in check.problems:
        print(line)
    if args.verbose:
        print(f'locals in different slots: {", ".join(check.moved_slots)}')
    print(f'{args.exe}: {len(check.problems)} differences; locals in the original slots in '
          f'{len(check.same_slots)} functions, in different slots in {len(check.moved_slots)}')
    if args.max_moved is not None and len(check.moved_slots) > args.max_moved:
        print(f'expected at most {args.max_moved} functions with locals in different slots')
        return 1
    return 1 if check.problems else 0


if __name__ == '__main__':
    sys.exit(main())

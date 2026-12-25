#!/usr/bin/env python3
"""Show which names put the locals of a C function in their original stack slots.

    tools/msc_slots.py [-a] {start,egame,end} [function...]

Needs an up to date build. Compiles the sources again for a listing with the
slot of each local, and pairs those with the original slots. For each function
with locals in other slots (-a: every function) it lists the locals from the top
of the frame down, as they should be:

  original slot, current slot, hash, name, and what to do

Slots follow the hash of the name (see msc_hash.py), so the hashes have to go up
from top to bottom. The largest possible set of names is kept, the others need a
name with a hash in the range shown. Locals with the same hash have to be
declared from the bottom up. A gap is a local the original declares but doesn't use,
or one that lives in a register: those get a slot too.
"""
import argparse
import collections
import os
import re
import subprocess
import sys
import tempfile

from msc_hash import msc_hash
from strict_check import ROOT, Checker

FLAGS = re.compile(r'dosbuild\.sh cc \S+ -i (\S+\.c) -o (\S+) -f "([^"]*)"')


def compile_commands(exe):
    """Source file and compiler flags of each C file in the executable."""
    out = subprocess.run(['make', '-nB', f'build/{exe}.exe'], cwd=ROOT, check=True, capture_output=True, text=True).stdout
    return [(m.group(1), m.group(3)) for m in FLAGS.finditer(out)]


def listings(commands):
    """The assembly listing of each source file."""
    with tempfile.TemporaryDirectory() as tmp:
        with open(f'{tmp}/run.bat', 'w', newline='\r\n') as f:
            for n, (source, flags) in enumerate(commands):
                path = source.split('/', 1)[1].replace('/', '\\')
                f.write(f'cl {flags} /c /Fae:\\{n}.asm /Foe:\\{n}.obj {path} > e:\\{n}.log\n')
        dos = ['mount c dos', 'mount d src', f'mount e {tmp}', 'set PATH=Z:\\;C:\\msc510\\bin;C:\\msc510\\binb',
               'set INCLUDE=C:\\msc510\\include', 'set TMP=E:\\', 'd:', 'call e:\\run.bat', 'exit']
        subprocess.run([os.environ.get('DOSBOX', 'dosbox'), '-conf', 'conf/toolchain.conf',
                        *(arg for command in dos for arg in ('-c', command))],
                       cwd=ROOT, env={**os.environ, 'SDL_VIDEODRIVER': 'dummy'}, capture_output=True, timeout=300)
        files = {name.lower(): name for name in os.listdir(tmp)}
        for n, (source, _) in enumerate(commands):
            if f'{n}.asm' not in files:
                sys.exit(f'{source} did not compile')
            with open(f'{tmp}/{files[f"{n}.asm"]}', encoding='latin-1') as f:
                yield source, f.read()


def read_listing(text):
    """Locals of each function as (name, offset). Registers have offset None."""
    functions, current = {}, None
    for line in text.splitlines():
        m = re.match(r'_(\w+)\s+PROC', line)
        if m:
            current = functions.setdefault(m.group(1), [])
        m = re.match(r';\s+(\w+) = (-\d+)$', line.rstrip())
        if m and current is not None:
            current.append((m.group(1), int(m.group(2))))
        m = re.match(r';\s+register \w+ = (\w+)$', line.rstrip())
        if m and current is not None:
            current.append((m.group(1), None))
    return functions


def original_slots(names, pairs):
    """The original offset of each local that the code uses, from pairs of original and current offsets."""
    bases, slots = sorted({offset for _, offset in names if offset is not None}), collections.defaultdict(set)
    for ref, tgt in pairs:
        base = max((b for b in bases if b <= tgt), default=None)
        if base is not None:
            slots[base].add(ref - (tgt - base))
    return slots


def keepable(hashes):
    """Indices of the longest part of the list that already goes up."""
    best = []
    for i, h in enumerate(hashes):
        chain = max((b for b in best if hashes[b[-1]] <= h), key=len, default=[])
        best.append(chain + [i])
    return set(max(best, key=len, default=[]))


def show(name, source, names, pairs, frames):
    slots = original_slots(names, pairs)
    print(f'{name} ({source}), frame {frames[0]}' + ('' if frames[0] == frames[1] else f', {frames[1]} in the rebuild'))
    used = sorted(((min(slots[offset]), offset, local) for local, offset in names if offset in slots), reverse=True)
    hashes = [msc_hash(local) for _, _, local in used]
    keep = keepable(hashes)
    for i, (ref, tgt, local) in enumerate(used):
        note = ''
        if i not in keep:
            low = max((hashes[k] for k in keep if k < i), default=0)
            high = min((hashes[k] for k in keep if k > i), default=15)
            note = f'needs hash {low}..{high}' if low < high else f'needs hash {low}'
        elif any(k > i and hashes[k] == hashes[i] and used[k][1] > tgt for k in keep):
            note = 'declare after the next one'
        if len(slots[tgt]) > 1:
            note += f' (also at {sorted(slots[tgt])})'
        print(f'  {ref:6} {tgt:6} {hashes[i]:3} {local:20} {note}'.rstrip())
    for title, rest in (('registers', [n for n in names if n[1] is None]),
                        ('not used by the code', [n for n in names if n[1] is not None and n[1] not in slots])):
        if rest:
            print(f'  {title}: ' + ', '.join(f'{local} (hash {msc_hash(local)}' + (f', now {offset})' if offset else ')')
                                             for local, offset in rest))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('exe', choices=['start', 'egame', 'end'])
    parser.add_argument('functions', nargs='*', metavar='function')
    parser.add_argument('-a', '--all', action='store_true', help='also list functions that are right')
    args = parser.parse_args()

    check = Checker(args.exe)
    check.run()
    for source, text in listings(compile_commands(args.exe)):
        for name, names in read_listing(text).items():
            pairs, frames = check.local_pairs.get(name, set()), check.frames.get(name, (0, 0))
            wrong = frames[0] != frames[1] or any(r != t for r, t in pairs)
            if name in args.functions or not args.functions and (wrong or args.all):
                show(name, source, names, pairs, frames)


if __name__ == '__main__':
    main()

#!/bin/bash
# Regenerate goldens/render_reference.txt with the C renderer of f15se2-re, or with --print show
# what that renderer draws in each case. The renderer is taken from a git revision:
#   tests/update_render_reference.sh [--print] [revision, default upstream/main]
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
print=
if [ "${1:-}" = --print ]; then
    print=1
    shift
fi
revision=${1:-upstream/main}

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
git -C "$root" archive "$revision" src | tar -x -C "$work"
src=$work/src

# The port divides exactly where the original drops the lowest 8 bits of a quotient that doesn't
# fit in 16. Do the same here, so that this isn't reported as a difference.
lossy='if (quotient != (int16)quotient) quotient = '
if [ "$(grep -cF "$lossy" "$src/noasm/eg3drast.c")" != 1 ]; then
    echo "divideByDepth() in $revision has changed, update this script" >&2
    exit 1
fi
grep -vF "$lossy" "$src/noasm/eg3drast.c" > "$work/eg3drast.c"
mv "$work/eg3drast.c" "$src/noasm/eg3drast.c"

"${CXX:-g++}" -x c++ -std=c++17 -O1 -w -Wno-narrowing -fwrapv -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -DBUGFIX -DSTRICT_TYPES -DNO_ASM -DF15SE2_RE '-DF15_GOLDEN_DIR=""' \
    -I"$src/compat64" -I"$src" -I"$src/shared" \
    "$root/tests/render_reference_behavior_tests.cpp" "$src/noasm/eg3drast.c" "$src/noasm/eg3dmath.c" "$src/egdata.c" \
    -o "$work/render"

if [ -n "$print" ]; then
    "$work/render" --print
else
    "$work/render" --write "$root/tests/goldens/render_reference.txt"
fi

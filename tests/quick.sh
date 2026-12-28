#!/bin/sh
# quick.sh -- the README's Getting started section, run rather than read.
#
#   sh tests/quick.sh
#
# The commands are lifted out of README.md itself, so the section cannot say
# one thing while the tree does another. Everything it needs is checked in;
# no corpus, no card, no toolchain past a C compiler and NASM.

set -u

cd "$(dirname "$0")/.."
bad=0
T=/tmp/lt_quick.$$
L=/tmp/lt_quickl.$$
P=/tmp/lt_quickp.$$

unset LATIMER_ROOT
export PREFIX="$P"
case $(uname -s) in
    MINGW*|MSYS*|CYGWIN*) PATH="$P/lib/latimer:$PATH" ;;
    *) PATH="$P/bin:$PATH" ;;
esac
export PATH

awk '/^## Getting started$/ {on = 1; next}
     /^## / {on = 0}
     on && /^    [^ ]/ {sub(/^    /, ""); print}' README.md > "$L"

if [ ! -s "$L" ]; then
    echo "[quick] README.md has no Getting started section, or nothing indented in it"
    rm -f "$L"
    exit 1
fi

echo "[quick] $(wc -l < "$L" | tr -d ' ') commands, out of README.md"
: > "$T"
while read -r cmd; do
    cmd=${cmd#sudo }
    printf '  %s\n' "$cmd"
    if sh -c "$cmd" >> "$T" 2>&1; then continue; fi
    echo "  that exited $?"
    bad=1
done < "$L"
[ "$bad" -ne 0 ] && sed 's/^/  | /' "$T"

echo "[quick] the same kernel through three front ends agrees"
n=$(grep -c '^  scratch  ' "$T")
u=$(grep '^  scratch  ' "$T" | sort -u | wc -l | tr -d ' ')
if [ "$n" -lt 3 ]; then
    echo "  only $n of the three runs reported a digest"
    bad=1
elif [ "$u" -ne 1 ]; then
    echo "  $n runs gave $u different digests"
    grep '^  scratch  ' "$T" | sort -u | sed 's/^/  /'
    bad=1
else
    echo "  clean, $n runs, $(grep -m1 '^  scratch  ' "$T" | awk '{print $2}')"
fi

echo "[quick] the program that owns none of Latimer gets the right answer"
if grep -q 'all agree' "$T"; then
    grep 'all agree' "$T" | sed 's/^/  /'
else
    echo "  ltdemo never said its lanes agreed"
    bad=1
fi

echo "[quick] a Tensix wait runs once the state it starts from has met it"
W=/tmp/lt_quickw.$$.ttx
{ printf '\005\000\200\246'; cat tests/kernels/tri_sfpu.ttx; } > "$W"
latimer run "$W" wormhole > "$T" 2>&1
if grep -q '^  scratch  ' "$T"; then
    echo "  it ran with sem0 at nought"
    bad=1
fi
latimer run "$W" wormhole sem0=1 > "$T" 2>&1
if grep -q '^  scratch  ' "$T"; then
    echo "  clean, refused at nought and ran with sem0=1"
else
    echo "  it did not run with sem0=1"
    sed 's/^/  | /' "$T"
    bad=1
fi

rm -f "$T" "$L" "$W"
rm -rf "$P"
if [ "$bad" -ne 0 ]; then
    echo "quick: failed"
    exit 1
fi
echo "quick: clean"

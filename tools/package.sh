#!/bin/sh
# package.sh -- build what a release ships, stage it outside the tree, prove
# it runs from there, and leave one archive in the tree's root.
#
#   sh tools/package.sh linux-x86_64 | linux-aarch64 | windows-x86_64

set -eu

cd "$(dirname "$0")/.."
NAME=${1:?name the platform}
case $(uname -s) in MINGW*|MSYS*|CYGWIN*) X=.exe; WIN=1 ;; *) X=; WIN=0 ;; esac

# ---- Build ----

make -j4
make -j4 latimer ltdemo ltrace ltdbg ltas scan crtshim cblshim hsashim
[ "$WIN" -eq 1 ] || make -j4 passing

# ---- Stage ----

VER=$(./latimer$X --help | awk 'NR == 1 { print $2 }')
DIR="latimer-$VER-$NAME"
OUT=$(mktemp -d 2>/dev/null || echo "${TMPDIR:-/tmp}/lt_pkg.$$")
mkdir -p "$OUT/$DIR/tests/kernels"

for t in latimer ltrun ltdemo ltrace ltdbg ltas scan; do
    cp "$t$X" "$OUT/$DIR/"
done
if [ "$WIN" -eq 1 ]; then
    cp nvcuda.dll cudart64_12.dll cublas64_12.dll hsa-runtime64.dll "$OUT/$DIR/"
else
    cp libcuda.so.1 libcudart.so.12 libcublas.so.12 libhsa-runtime64.so \
       libpassing.so "$OUT/$DIR/"
fi
cp tests/kernels/tri_vadd.hsaco tests/kernels/tri_vadd.cubin \
   tests/kernels/tri_vadd.ptx "$OUT/$DIR/tests/kernels/"
cp LICENSE README.md "$OUT/$DIR/"
cp -r docs "$OUT/$DIR/"

# ---- Nothing a stranger has not got ----

if [ "$WIN" -eq 1 ]; then
    for f in "$OUT/$DIR"/*.exe "$OUT/$DIR"/*.dll; do
        odd=$(objdump -p "$f" | awk '/DLL Name/ { print $3 }' \
              | grep -viE '^(KERNEL32|ucrtbase|WS2_32|ADVAPI32|USER32|api-ms-win-.*|nvcuda|cudart64_12|cublas64_12)\.dll$' || true)
        if [ -n "$odd" ]; then
            echo "package: $(basename "$f") wants $(echo $odd), which a clean Windows has not got"
            exit 1
        fi
    done
fi

# ---- Smoke, with the tree out of reach ----

(
    cd "$OUT/$DIR"
    unset LATIMER_ROOT
    PATH="$PWD:$PATH"
    a=$(latimer$X run --host cpu tests/kernels/tri_vadd.cubin | tail -1)
    b=$(latimer$X run --host cpu tests/kernels/tri_vadd.hsaco | tail -1)
    c=$(latimer$X run --host cpu tests/kernels/tri_vadd.ptx   | tail -1)
    echo "package: cubin $a"
    echo "package: hsaco $b"
    echo "package: ptx   $c"
    [ "$a" = "$b" ] && [ "$b" = "$c" ] || { echo "package: the three digests differ"; exit 1; }
    LT_HOST=cpu latimer$X ./ltdemo$X tests/kernels/tri_vadd.cubin 2>&1 | tee run.log
    grep -q "installed in" run.log || { echo "package: the launcher did not run as installed"; exit 1; }
    grep -q "all agree" run.log    || { echo "package: the demo did not agree"; exit 1; }
    rm -f run.log
)

# ---- Archive ----

HERE=$(pwd)
if [ "$WIN" -eq 1 ]; then
    rm -f "$DIR.zip"
    ( cd "$OUT" && zip -q -r "$HERE/$DIR.zip" "$DIR" )
    echo "package: $DIR.zip"
else
    tar -C "$OUT" -czf "$DIR.tar.gz" "$DIR"
    echo "package: $DIR.tar.gz"
fi
rm -rf "$OUT"

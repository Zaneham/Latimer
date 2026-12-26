#!/bin/sh
# gcn.sh -- assay every entry in spec/gcn/*.spec against llvm-mc, at every
# target in the entry's range. The probe word for an entry is built from
# the spec's own match, width and field-op lines for that target, so a
# wrong layout fails here just as a wrong opcode does.
#
#   sh tests/assay/gcn.sh [-v]

set -u

VERBOSE=0
[ $# -gt 0 ] && [ "$1" = "-v" ] && VERBOSE=1

MC="${LLVM_MC:-}"
if [ -z "$MC" ]; then
    for c in /c/LLVM/bin/llvm-mc.exe llvm-mc /usr/bin/llvm-mc; do
        command -v "$c" >/dev/null 2>&1 && { MC="$c"; break; }
    done
fi
[ -n "$MC" ] || { echo "assay: no llvm-mc found, skipping"; exit 0; }

VER=$("$MC" --version 2>/dev/null | awk '/LLVM version/ { print $3 }')
printf 'assay: %s, LLVM %s\n' "$MC" "${VER:-unknown}"

TGTS=$(awk '/^target/ { print $2 }' spec/gcn/targets.spec | tr '\n' ' ')

KNOWN=""
skipped=""
for t in $TGTS; do
    if echo '0x00,0x00,0x80,0xbf' \
       | "$MC" --arch=amdgcn --mcpu="$t" --disassemble 2>/dev/null \
       | grep -q s_nop; then
        KNOWN="$KNOWN $t"
    else
        skipped="$skipped $t"
    fi
done
[ -z "$skipped" ] || printf 'assay: LLVM %s does not know%s\n' "${VER:-?}" "$skipped"

RES=$(mktemp 2>/dev/null || echo "/tmp/mcassay.$$")
trap 'rm -f "$RES" "$RES.lay" "$RES.got"' EXIT
: > "$RES"

LAYOUT='
function tix(t,   i) { for (i = 1; i <= nt; i++) if (T[i] == t) return i; return 0 }
function inr(r,   p, lo, hi) {
    if (r == "") return 1
    p = index(r, "..")
    if (p == 0) return r == t
    lo = substr(r, 1, p - 1); hi = substr(r, p + 2)
    return tix(t) >= tix(lo) && (hi == "" || tix(t) <= tix(hi))
}
function bin(s,   i, v) {
    v = 0
    if (substr(s, 1, 2) == "0b") { for (i = 3; i <= length(s); i++) v = v * 2 + substr(s, i, 1) }
    else if (substr(s, 1, 2) == "0x") { for (i = 3; i <= length(s); i++) v = v * 16 + index("0123456789abcdef", tolower(substr(s, i, 1))) - 1 }
    else v = s + 0
    return v
}
function lo(r,   p) { p = index(r, ":"); return (p > 0) ? substr(r, p + 1) + 0 : r + 0 }
function hi(r,   p) { p = index(r, ":"); return (p > 0) ? substr(r, 1, p - 1) + 0 : r + 0 }
BEGIN { nt = split(tgts, T, " "); base = 0; have = 0 }
$1 == "width" { if (inr(($3 == "in") ? $4 : "")) ndw = $2 / 32 }
$1 == "match" { if (inr(($5 == "in") ? $6 : "")) { base += bin($4) * 2 ^ lo($2); have = 1 } }
$1 == "field" { if (inr(($4 == "in") ? $5 : "")) fpos[$2] = lo($3) }
$1 == "field" && $2 == "op" { if (inr(($4 == "in") ? $5 : "")) { shift = lo($3); nop = 2 ^ (hi($3) - lo($3) + 1) } }
$1 == "insn" {
    op = ""; r = ""; pw = 0
    for (i = 3; i <= NF; i++) {
        if (substr($i, 1, 3) == "op=") op = substr($i, 4)
        if ($i == "in") r = $(i + 1)
        if ($i == "pin") {
            e = index($(i + 1), "=")
            pw = bin(substr($(i + 1), e + 1)) * 2 ^ fpos[substr($(i + 1), 1, e - 1)]
        }
    }
    if (op != "" && inr(r)) ent[n++] = $2 " " op " " pw
}
END {
    if (!have || n == 0) exit
    printf "%d %d %d %d\n", base, shift, nop, ndw
    for (i = 0; i < n; i++) print ent[i]
}'

PARSE='
function hex(s,   i, v) {
    v = 0
    for (i = 3; i <= length(s); i++) v = v * 16 + index("0123456789abcdef", substr(s, i, 1)) - 1
    return v
}
/encoding: / {
    split($0, h, "encoding: "); gsub(/[][]/, "", h[2]); split(h[2], b, ",")
    dw = hex(b[1]) + hex(b[2]) * 256 + hex(b[3]) * 65536 + hex(b[4]) * 16777216
    op = int(dw / 2 ^ shift) % nop
    if (op * (2 ^ shift) + base != dw) next
    if (op in seen) next
    seen[op] = 1
    sub(/^[ \t]+/, "", $0)
    nm = $1
    d = index($0, " :: ")
    if (d > 0) { split(substr($0, d + 4), q, " "); nm = nm "__" q[1] }
    print pw, op, nm
}'

# One pass over what llvm-mc said and what the spec claims. A process per
# instruction costs more than the comparing does.
JOIN='
function hexv(s,   i, c, d, v) {
    sub(/^0[xX]/, "", s)
    v = 0
    for (i = 1; i <= length(s); i++) {
        c = tolower(substr(s, i, 1))
        d = index("0123456789abcdef", c) - 1
        v = v * 16 + d
    }
    return v
}
NR == FNR { g[$1 " " $2] = $3; next }
FNR == 1  { next }
{
    got = g[$3 " " hexv($2)]
    if (got == $1) {
        print "ok" >> res
        if (verbose == 1) printf "  ok   %-22s op=%-6s %s\n", $1, $2, t
    } else {
        print "bad" >> res
        printf "  BAD  %-22s op=%-6s %-8s llvm-mc says %s\n", $1, $2, t, (got == "" ? "<nothing>" : got)
    }
}'

fill() {
    case "$1:$2" in
        vop2:*|vop2k:*|vopc:*)  echo 512 0 ;;
        # per llvm-mc v_pk_add_f16
        vop3p:*)        echo 16384 0x18000000 ;;
        # per llvm-mc v_mfma_f32_32x32x8_f16
        mai:*)          echo 16384 0 ;;
        # per llvm-mc v_mov_b32_dpp
        vop1dpp:*|vop2dpp:*|vopcdpp:*)     echo 0 0xFF00E400 ;;
        # per llvm-mc v_mov_b32_dpp8
        vop1dpp8:*|vop2dpp8:*|vopcdpp8:*)  echo 0 0xFAC68800 ;;
        # per llvm-mc v_mov_b32_sdwa
        vop1sdwa:*)     echo 0 0x00060600 ;;
        vop2sdwa:*|vopcsdwa:*)  echo 0 0x06060600 ;;
        mubuf:gfx1200)  echo 0 8388608 ;;
        flat:gfx10*)    echo 0 8192000 ;;
        flat:gfx11*)    echo 0 8126464 ;;
        # per llvm-mc flat_load_u8
        flat:gfx1200)   echo 124 0 ;;
        *)              echo 0 0 ;;
    esac
}

for spec in spec/gcn/*.spec; do
    fmt=$(awk '/^format/ { print $2; exit }' "$spec")
    grep -q '^match' "$spec" || continue
    n=0

    for t in $KNOWN; do
        awk -v t="$t" -v tgts="$TGTS" "$LAYOUT" "$spec" > "$RES.lay"
        [ -s "$RES.lay" ] || continue
        read -r base shift nop ndw < "$RES.lay"
        fl=$(fill "$fmt" "$t")
        lo=${fl% *}
        hi=${fl#* }
        base=$(( base | lo ))

        : > "$RES.got"
        for pw in $(tail -n +2 "$RES.lay" | awk '{ print $3 }' | sort -un); do
            pbase=$(( base | pw ))
            tail -n +2 "$RES.lay" | awk -v p="$pw" '$3 == p { print $1, $2 }' \
            | while read -r mnem ophex; do
                w=$(( pbase | ( $(( ophex )) << shift ) ))
                printf '0x%02x,0x%02x,0x%02x,0x%02x' \
                    $(( w & 0xff ))         $(( (w >> 8)  & 0xff )) \
                    $(( (w >> 16) & 0xff )) $(( (w >> 24) & 0xff ))
                printf ',0x%02x,0x%02x,0x%02x,0x%02x' \
                    $(( hi & 0xff ))         $(( (hi >> 8)  & 0xff )) \
                    $(( (hi >> 16) & 0xff )) $(( (hi >> 24) & 0xff ))
                k=2
                while [ "$k" -le "$ndw" ]; do printf ',0x00,0x00,0x00,0x00'; k=$(( k + 1 )); done
                printf '\n'
            done | "$MC" --arch=amdgcn --mcpu="$t" --disassemble --show-encoding 2>/dev/null \
                 | awk -v base="$pbase" -v shift="$shift" -v nop="$nop" -v pw="$pw" \
                       "$PARSE" >> "$RES.got"
        done

        awk -v t="$t" -v verbose="$VERBOSE" -v res="$RES" "$JOIN" "$RES.got" "$RES.lay"
        n=$(( n + $(tail -n +2 "$RES.lay" | wc -l) ))
    done
    printf '[%s] %s, %s checks\n' "$fmt" "$spec" "$n"
done

ok=$(grep -c '^ok$'   "$RES" || true)
bad=$(grep -c '^bad$' "$RES" || true)

printf 'assay: %s checks agree, %s disagree\n' "$ok" "$bad"
[ "$bad" -eq 0 ]

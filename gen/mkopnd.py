#!/usr/bin/env python3
# mkopnd.py -- probe every target for what a source operand value is called
# and emit spec/gcn/opnd.spec with ranges derived from what llvm-mc says.
#
# Two probes. s_mov_b32 varies the 8-bit ssrc0 of SOP1 over 0..255, and
# v_mov_b32_e64 varies the 9-bit src0 of VOP3 over 0..511. The second is
# what says where the VGPR file starts; the first is what says where the
# SGPR file ends, which moves at gfx1010.
#
#   python gen/mkopnd.py
#
# LLVM_MC names the assembler, the way gen/probe.sh takes it.

import os
import re
import subprocess

MC = os.environ.get("LLVM_MC") or "C:/LLVM/bin/llvm-mc.exe"
PAD = 0xBF800000
MARK = 0xBF800007
ALT = 0xBF800001

# s_mov_b32 in SOP1 and v_mov_b32_e64 in VOP3, per target.
SMOV = {"gfx900": 0x00, "gfx90a": 0x00, "gfx942": 0x00,
        "gfx1010": 0x03, "gfx1011": 0x03, "gfx1012": 0x03, "gfx1013": 0x03, "gfx1030": 0x03,
        "gfx1100": 0x00, "gfx1150": 0x00, "gfx1151": 0x00, "gfx1200": 0x00}
VMOV = {"gfx900": 0x141, "gfx90a": 0x141, "gfx942": 0x141,
        "gfx1010": 0x181, "gfx1011": 0x181, "gfx1012": 0x181, "gfx1013": 0x181, "gfx1030": 0x181,
        "gfx1100": 0x181, "gfx1150": 0x181, "gfx1151": 0x181, "gfx1200": 0x181}
VSIG = {"gfx900": 0xD0000000, "gfx90a": 0xD0000000, "gfx942": 0xD0000000,
        "gfx1010": 0xD4000000, "gfx1011": 0xD4000000, "gfx1012": 0xD4000000,
        "gfx1013": 0xD4000000, "gfx1030": 0xD4000000, "gfx1100": 0xD4000000, "gfx1150": 0xD4000000,
        "gfx1151": 0xD4000000, "gfx1200": 0xD4000000}


def targets():
    out = []
    for ln in open("spec/gcn/targets.spec"):
        w = ln.split()
        if w and w[0] == "target":
            out.append(w[1])
    return out


def hexrow(words):
    b = []
    for w in words:
        b += [(w >> (8 * i)) & 0xFF for i in range(4)]
    return ",".join("0x%02x" % x for x in b)


def run(tgt, rows, pat, pad=PAD):
    """Disassemble each encoding between s_nop 7 markers so a rejected one
    cannot slide the answers along. Every probe carries a pad dword because
    a value of 255 takes the next one as its literal."""
    src = []
    for w in rows:
        src.append(hexrow(w + [pad]))
        src.append(hexrow([MARK]))
    r = subprocess.run([MC, "--arch=amdgcn", "--mcpu=" + tgt, "--disassemble"],
                       input="\n".join(src), capture_output=True, text=True)
    txt = [l.strip() for l in r.stdout.splitlines()
           if l.strip() and not l.strip().startswith(".")]
    got = {}
    k = 0
    chunk = []
    for line in txt:
        if line == "s_nop 7":
            hit = [c for c in chunk if not c.startswith("s_nop")]
            if len(hit) == 1:
                m = re.match(pat, hit[0])
                if m:
                    got[k] = m.group(1).strip()
            k += 1
            chunk = []
            continue
        chunk.append(line)
    if k != len(rows):
        raise SystemExit("mkopnd: %s: %d probes, %d markers back"
                         % (tgt, len(rows), k))
    return got


def scalars(tgt, pad=PAD):
    w = 0xBE800000 | (SMOV[tgt] << 8)
    rows = [[w | v] for v in range(256)]
    return run(tgt, rows, r"s_mov_b32\s+s0,\s*([^/]+?)\s*(?://.*)?$", pad)


def literal(tgt):
    """The value whose text follows the word after it is the literal escape."""
    a = scalars(tgt, PAD)
    b = scalars(tgt, ALT)
    hit = [v for v in a if v in b and a[v] != b[v]]
    if len(hit) != 1:
        raise SystemExit("mkopnd: %s: %d values read the next word" % (tgt, len(hit)))
    return hit[0]


def vectors(tgt):
    lo = VSIG[tgt] | (VMOV[tgt] << 16)
    rows = [[lo, v & 0x1FF] for v in range(512)]
    return run(tgt, rows, r"v_mov_b32_e64\s+v0,\s*([^/]+?)\s*(?://.*)?$")


def filerun(m, pfx, first=0):
    """How many consecutive values from first print as pfx<index>."""
    n = 0
    while True:
        v = first + n
        if m.get(v) != "%s%d" % (pfx, n):
            return n
        n += 1


def runs(rows, tgts):
    """Collapse a per-target value into the target ranges that share it."""
    out = []
    for k in sorted(rows[tgts[0]]):
        i = 0
        while i < len(tgts):
            v = rows[tgts[i]].get(k)
            j = i
            while j + 1 < len(tgts) and rows[tgts[j + 1]].get(k) == v:
                j += 1
            if v is not None:
                lo = "" if i == 0 else tgts[i]
                hi = "" if j == len(tgts) - 1 else tgts[j]
                out.append((k, v, "" if (lo == "" and hi == "") else lo + ".." + hi))
            i = j + 1
    return out


def spanof(lo, hi, tgts):
    if lo == 0 and hi == len(tgts) - 1:
        return ""
    return ("" if lo == 0 else tgts[lo]) + ".." + ("" if hi == len(tgts) - 1 else tgts[hi])


def collapse(per, tgts):
    """One row per run of targets that agree on a scalar quantity."""
    out = []
    i = 0
    while i < len(tgts):
        j = i
        while j + 1 < len(tgts) and per[tgts[j + 1]] == per[tgts[i]]:
            j += 1
        out.append((per[tgts[i]], spanof(i, j, tgts)))
        i = j + 1
    return out


def main():
    tgts = targets()
    sc = {t: scalars(t) for t in tgts}
    vc = {t: vectors(t) for t in tgts}

    lit = {t: literal(t) for t in tgts}
    nsgpr = {t: filerun(sc[t], "s") for t in tgts}
    nvgpr = {}
    vbase = {}
    for t in tgts:
        b = next((v for v in range(256, 512) if vc[t].get(v) == "v0"), None)
        if b is None:
            raise SystemExit("mkopnd: %s: no VGPR file in the 9-bit map" % t)
        vbase[t] = b
        nvgpr[t] = filerun(vc[t], "v", b)

    named = {}
    for t in tgts:
        named[t] = {}
        for v, s in sc[t].items():
            if v < nsgpr[t] or v == lit[t] or re.fullmatch(r"[sv]\d+", s):
                continue
            if "/*" in s or " " in s:
                continue
            named[t][v] = s

    with open("spec/gcn/opnd.spec", "w", newline="\n") as f:
        f.write("# Generated from llvm-mc by gen/mkopnd.py. Do not edit.\n"
                "# AMDGCN source operand values, what each one is called.\n\n")
        f.write("isa     gcn\nformat  opnd\nsource  llvm-mc\n\n")
        for key, per in (("lit", lit), ("sgpr", nsgpr), ("vbase", vbase),
                         ("vgpr", nvgpr)):
            for n, span in collapse(per, tgts):
                row = "%-8s%-6d%s" % (key, n, ("in " + span) if span else "")
                f.write(row.rstrip() + "\n")
        f.write("\n")
        for v, nm, span in runs(named, tgts):
            row = "name    %-4d%-26s%s" % (v, nm, ("in " + span) if span else "")
            f.write(row.rstrip() + "\n")
    print("mkopnd: %d targets, %d named values"
          % (len(tgts), len(runs(named, tgts))))


main()

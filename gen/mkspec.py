#!/usr/bin/env python3
# mkspec.py -- probe every target and emit specs with ranges derived from
# what llvm-mc says rather than assumed. Field layouts are listed here per
# era and every one was read back from llvm-mc encodings before it went in.
#
#   python gen/mkspec.py

import subprocess
import sys

G9, G10, G11, G12 = "gfx900..gfx942", "gfx1010..gfx1030", "gfx1100..gfx1151", "gfx1200"
G9_10, G9_11, G10_UP, G11_UP = "gfx900..gfx1030", "gfx900..gfx1151", "gfx1010..", "gfx1100.."
CDNA2, CDNA3 = "gfx90a", "gfx942"
CDNA = "gfx90a..gfx942"

# per llvm-mc v_mov_b32_dpp
DPPF = [("rowmsk", "63:60", ""), ("bankmsk", "59:56", ""), ("dppmod", "55:52", ""),
        ("bc", "51", ""), ("fi", "50", G10_UP), ("rsv", "50:49", G9),
        ("rsv", "49", G10_UP), ("dppctl", "48:40", ""), ("vsrc0", "39:32", "")]

# per llvm-mc v_mov_b32_dpp8
DP8F = [("dppsel", "63:40", ""), ("vsrc0", "39:32", "")]

# per llvm-mc v_mov_b32_sdwa
SDW1 = [("rsv", "63:56", ""), ("s0mod", "55:48", ""), ("dstmod", "47:40", ""),
        ("vsrc0", "39:32", "")]

# per llvm-mc v_add_f32_sdwa
SDWF = [("s1mod", "63:56", ""), ("s0mod", "55:48", ""), ("dstmod", "47:40", ""),
        ("vsrc0", "39:32", "")]

# per llvm-mc v_cmp_lt_f32_sdwa
SDWC = [("s1mod", "63:56", ""), ("s0mod", "55:48", ""), ("sd", "47", ""),
        ("sdst", "46:40", ""), ("vsrc0", "39:32", "")]

DPP16, DPP8, SDWA = "0b011111010", "0b011101001", "0b011111001"

FLATF = [("offset", "95:72", G12), ("vaddr", "71:64", G12), ("vdata", "62:55", G12),
         ("th", "54:52", G12), ("scope", "51:50", G12), ("sve", "49", G12),
         ("vdst", "39:32", G12), ("op", "20:13", G12), ("saddr", "6:0", G12),
         ("vdst", "63:56", G9_11), ("sve", "55", G11), ("saddr", "54:48", G9_11),
         ("vdata", "47:40", G9_11), ("vaddr", "39:32", G9_11), ("op", "24:18", G9_11),
         # per llvm-mc flat_load_ushort
         ("scc", "25", CDNA2), ("sc1", "25", CDNA3),
         ("slc", "17", G9_10), ("seg", "17:16", G11), ("glc", "16", G9_10),
         ("seg", "15:14", G9_10), ("slc", "15", G11), ("glc", "14", G11),
         ("dlc", "13", G11), ("dlc", "12", G10), ("offset", "12:0", G9),
         ("offset", "11:0", G10), ("offset", "12:0", G11)]

FMT = {
 "sopp": ("SOPP: scalar with a 16-bit immediate and no register operands.",
          [(32, "")], [("31:23", "0b101111111", "")],
          [("op", "22:16", ""), ("simm", "15:0", "")]),
 "sop1": ("SOP1: one scalar source, one scalar destination.",
          [(32, "")], [("31:23", "0b101111101", "")],
          [("sdst", "22:16", ""), ("op", "15:8", ""), ("ssrc0", "7:0", "")]),
 "sopc": ("SOPC: scalar compare, result to SCC.",
          [(32, "")], [("31:23", "0b101111110", "")],
          [("op", "22:16", ""), ("ssrc1", "15:8", ""), ("ssrc0", "7:0", "")]),
 "sopk": ("SOPK: scalar with a 16-bit immediate.",
          [(32, "")], [("31:28", "0b1011", "")],
          [("op", "27:23", ""), ("sdst", "22:16", ""), ("simm", "15:0", "")]),
 "sop2": ("SOP2: two scalar sources, one scalar destination.",
          [(32, "")], [("31:30", "0b10", "")],
          [("op", "29:23", ""), ("sdst", "22:16", ""), ("ssrc1", "15:8", ""),
           ("ssrc0", "7:0", "")]),
 "vop2": ("VOP2: vector ALU, two sources, one VGPR destination.",
          [(32, "")], [("31:31", "0b0", "")],
          [("op", "30:25", ""), ("vdst", "24:17", ""), ("vsrc1", "16:9", ""),
           ("src0", "8:0", "")]),
 "vop1": ("VOP1: vector ALU, one source, one VGPR destination.",
          [(32, "")], [("31:25", "0b0111111", "")],
          [("vdst", "24:17", ""), ("op", "16:9", ""), ("src0", "8:0", "")]),
 "vopc": ("VOPC: vector compare, result to VCC or EXEC.",
          [(32, "")], [("31:25", "0b0111110", "")],
          [("op", "24:17", ""), ("vsrc1", "16:9", ""), ("src0", "8:0", "")]),
 "vop3": ("VOP3A: vector ALU, three sources with modifiers.",
          [(64, "")], [("31:26", "0b110100", G9), ("31:26", "0b110101", G10_UP)],
          [("neg", "63:61", ""), ("omod", "60:59", ""), ("src2", "58:50", ""),
           ("src1", "49:41", ""), ("src0", "40:32", ""), ("op", "25:16", ""),
           ("clamp", "15", ""), ("opsel", "14:11", ""), ("abs", "10:8", ""),
           ("vdst", "7:0", "")]),
 "vop3b": ("VOP3B: vector ALU with a scalar destination as well.",
          [(64, "")], [("31:26", "0b110100", G9), ("31:26", "0b110101", G10_UP)],
          [("neg", "63:61", ""), ("omod", "60:59", ""), ("src2", "58:50", ""),
           ("src1", "49:41", ""), ("src0", "40:32", ""), ("op", "25:16", ""),
           ("clamp", "15", ""), ("sdst", "14:8", ""), ("vdst", "7:0", "")]),
 "smem": ("SMEM: scalar memory load.",
          [(64, "")], [("31:26", "0b110000", G9), ("31:26", "0b111101", G10_UP)],
          [("soffset", "63:57", ""), ("offset", "52:32", G9_11), ("offset", "55:32", G12),
           ("op", "25:18", G9_11), ("th", "24:23", G12), ("scope", "22:21", G12),
           ("op", "18:13", G12), ("imm", "17", G9), ("glc", "16", G9_10),
           ("soe", "14", G9), ("dlc", "14", G10), ("glc", "14", G11),
           ("dlc", "13", G11), ("sdata", "12:6", ""), ("sbase", "5:0", "")]),
 "flat": ("FLAT: vector memory through a flat address.",
          [(64, G9_11), (96, G12)],
          [("31:26", "0b110111", G9_11), ("15:14", "0b00", G9_10),
           ("17:16", "0b00", G11), ("31:24", "0b11101100", G12)], FLATF),
 "global": ("GLOBAL: vector memory through a global address.",
          [(64, G9_11), (96, G12)],
          [("31:26", "0b110111", G9_11), ("15:14", "0b10", G9_10),
           ("17:16", "0b10", G11), ("31:24", "0b11101110", G12)], FLATF),
 "scratch": ("SCRATCH: vector memory through a private address.",
          [(64, G9_11), (96, G12)],
          [("31:26", "0b110111", G9_11), ("15:14", "0b01", G9_10),
           ("17:16", "0b01", G11), ("31:24", "0b11101101", G12)],
          # per cdna3-isa 10.1 table 54
          FLATF + [("sve", "13", CDNA3)]),
 "ds": ("DS: local data share.",
          [(64, "")], [("31:26", "0b110110", "")],
          [("vdst", "63:56", ""), ("data1", "55:48", ""), ("data0", "47:40", ""),
           ("addr", "39:32", ""),
           # per llvm-mc ds_add_u32
           ("acc", "25", "gfx90a..gfx942"),
           ("op", "24:17", G9), ("op", "25:18", G10_UP),
           ("gds", "16", G9), ("gds", "17", "gfx1010..gfx1151"),
           ("offset1", "15:8", ""), ("offset0", "7:0", "")]),
 "mubuf": ("MUBUF: untyped buffer memory.",
          [(64, G9_11), (96, G12)],
          [("31:26", "0b111000", G9_11), ("31:26", "0b110001", G12)],
          [("offset", "95:72", G12), ("vaddr", "71:64", G12), ("idxen", "63", G12),
           ("offen", "62", G12), ("format", "61:55", G12), ("th", "54:52", G12),
           ("scope", "51:50", G12), ("srsrc", "49:41", G12), ("vdata", "39:32", G12),
           ("tfe", "22", G12), ("op", "21:14", G12), ("soffset", "6:0", G12),
           ("soffset", "63:56", G9_11), ("idxen", "55", G11), ("offen", "54", G11),
           ("slc", "54", G10), ("srsrc", "52:48", G9_11), ("vdata", "47:40", G9_11),
           ("vaddr", "39:32", G9_11), ("op", "25:18", G11), ("op", "24:18", G9_10),
           ("slc", "17", G9), ("dlc", "15", G10), ("glc", "14", G9_11),
           ("sc0", "14", CDNA3), ("sc1", "15", CDNA3),
           ("idxen", "13", G9_10), ("dlc", "13", G11), ("offen", "12", G9_10),
           ("slc", "12", G11), ("offset", "11:0", G9_11)]),
 "vop3p": ("VOP3P: packed math, two halves of a register at once.",
          [(64, "")], [("31:23", "0b110100111", G9), ("31:23", "0b110011000", G10_UP)],
          [("neglo", "63:61", ""), ("opselh", "60:59", ""), ("src2", "58:50", ""),
           ("src1", "49:41", ""), ("src0", "40:32", ""), ("op", "22:16", ""),
           ("clamp", "15", ""), ("opselh2", "14", ""), ("opsel", "13:11", ""),
           ("neghi", "10:8", ""), ("vdst", "7:0", "")]),
 "mai": ("VOP3P-MAI: the matrix cores, one wave-wide multiply-accumulate.",
          [(64, "")], [("31:23", "0b110100111", CDNA)],
          [("blgp", "63:61", ""),
           # per cdna3-isa 13.3.6.1
           ("acc", "60:59", ""), ("src2", "58:50", ""),
           ("src1", "49:41", ""), ("src0", "40:32", ""), ("op", "22:16", ""),
           ("acccd", "15", ""),
           ("abid", "14:11", ""), ("cbsz", "10:8", ""), ("vdst", "7:0", "")]),
 "vop1dpp": ("VOP1 under DPP: one source, permuted across the row.",
          [(64, "")], [("31:25", "0b0111111", ""), ("8:0", DPP16, "")],
          [("vdst", "24:17", ""), ("op", "16:9", "")] + DPPF),
 "vop2dpp": ("VOP2 under DPP: two sources, the first permuted across the row.",
          [(64, "")], [("31:31", "0b0", ""), ("8:0", DPP16, "")],
          [("op", "30:25", ""), ("vdst", "24:17", ""), ("vsrc1", "16:9", "")] + DPPF),
 "vopcdpp": ("VOPC under DPP: compare with the first source permuted.",
          [(64, "")], [("31:25", "0b0111110", ""), ("8:0", DPP16, "")],
          [("op", "24:17", ""), ("vsrc1", "16:9", "")] + DPPF),
 "vop1dpp8": ("VOP1 under DPP8: one source, permuted within the group of eight.",
          [(64, "")], [("31:25", "0b0111111", G10_UP), ("8:0", DPP8, G10_UP)],
          [("vdst", "24:17", ""), ("op", "16:9", "")] + DP8F),
 "vop2dpp8": ("VOP2 under DPP8: two sources, the first permuted within the group.",
          [(64, "")], [("31:31", "0b0", G10_UP), ("8:0", DPP8, G10_UP)],
          [("op", "30:25", ""), ("vdst", "24:17", ""), ("vsrc1", "16:9", "")] + DP8F),
 "vopcdpp8": ("VOPC under DPP8: compare with the first source permuted.",
          [(64, "")], [("31:25", "0b0111110", G10_UP), ("8:0", DPP8, G10_UP)],
          [("op", "24:17", ""), ("vsrc1", "16:9", "")] + DP8F),
 "vop1sdwa": ("VOP1 under SDWA: one source, a sub-dword of it.",
          [(64, "")], [("31:25", "0b0111111", G9_10), ("8:0", SDWA, G9_10)],
          [("vdst", "24:17", ""), ("op", "16:9", "")] + SDW1),
 "vop2sdwa": ("VOP2 under SDWA: two sources, a sub-dword of each.",
          [(64, "")], [("31:31", "0b0", G9_10), ("8:0", SDWA, G9_10)],
          [("op", "30:25", ""), ("vdst", "24:17", ""), ("vsrc1", "16:9", "")] + SDWF),
 "vopcsdwa": ("VOPC under SDWA: compare a sub-dword of each source.",
          [(64, "")], [("31:25", "0b0111110", G9_10), ("8:0", SDWA, G9_10)],
          [("op", "24:17", ""), ("vsrc1", "16:9", "")] + SDWC),
}

FILL = {
 "vop2": [(0x200, 0, "")], "vopc": [(0x200, 0, "")],
 "mubuf": [(0, 1 << 23, G12)],
 # per llvm-mc flat_load_u8
 "flat": [(0, 0x7D << 16, G10), (0, 0x7C << 16, G11), (0x7C, 0, G12)],
 # per llvm-mc v_pk_add_f16
 "vop3p": [(0x4000, 0x18000000, "")],
 # per llvm-mc v_mfma_f32_32x32x8_f16
 "mai": [(0x4000, 0, "")],
 # per llvm-mc v_mov_b32_dpp
 "vop1dpp": [(0, 0xFF00E400, "")], "vop2dpp": [(0, 0xFF00E400, "")],
 "vopcdpp": [(0, 0xFF00E400, "")],
 # per llvm-mc v_mov_b32_dpp8
 "vop1dpp8": [(0, 0xFAC68800, "")], "vop2dpp8": [(0, 0xFAC68800, "")],
 "vopcdpp8": [(0, 0xFAC68800, "")],
 # per llvm-mc v_mov_b32_sdwa
 "vop1sdwa": [(0, 0x00060600, "")], "vop2sdwa": [(0, 0x06060600, "")],
 "vopcsdwa": [(0, 0x06060600, "")],
}

# A mnemonic another spec file owns. The probe sees it in this format's
# opcode space and must not write a second entry for it.
OWNED = {
 "vop2": ("v_madmk_f32", "v_madak_f32", "v_fmamk_f32", "v_fmaak_f32",
          "v_madmk_f16", "v_madak_f16", "v_fmamk_f16", "v_fmaak_f16"),
 "vop1dpp": ("v_nop",), "vop1dpp8": ("v_nop",), "vop1sdwa": ("v_nop",),
}

# One probe, two spec files: a predicate on the probed name says which.
SPLIT = {
 "vop3p": ("mai", lambda m: m.startswith("v_mfma_") or m.startswith("v_smfmac_")),
}

BRANCH = {
 "s_branch": "is branch uncond  rel simm",
 "s_cbranch_scc0": "is branch  rel simm", "s_cbranch_scc1": "is branch  rel simm",
 "s_cbranch_vccz": "is branch  rel simm", "s_cbranch_vccnz": "is branch  rel simm",
 "s_cbranch_execz": "is branch diverge  rel simm",
 "s_cbranch_execnz": "is branch diverge  rel simm",
 "s_endpgm": "is branch exit", "s_endpgm_saved": "is branch exit",
 "s_setpc_b64": "is branch uncond", "s_swappc_b64": "is branch",
 "s_call_b64": "is branch", "s_cbranch_i_fork": "is branch",
 "s_cbranch_g_fork": "is branch", "s_cbranch_join": "is branch",
 "s_waitcnt": "is wait", "s_wait_idle": "is wait",
 "s_waitcnt_vscnt": "is wait", "s_waitcnt_vmcnt": "is wait",
 "s_waitcnt_expcnt": "is wait", "s_waitcnt_lgkmcnt": "is wait",
}

targets = [l.split()[1] for l in open("spec/gcn/targets.spec")
           if l.strip().startswith("target")]


def in_era(t, era):
    if era == "":
        return True
    if ".." not in era:
        return t == era
    lo, _, hi = era.partition("..")
    i = targets.index(t)
    return i >= targets.index(lo) and (hi == "" or i <= targets.index(hi))


def bits(r):
    hi, _, lo = r.partition(":")
    return int(hi), int(lo if lo else hi)


def layout(fmt, t):
    desc, widths, matches, fields = FMT[fmt]
    base = 0
    for r, v, era in matches:
        if in_era(t, era):
            base |= int(v, 0) << bits(r)[1]
    shift = nbits = None
    for name, r, era in fields:
        if name == "op" and in_era(t, era):
            hi, lo = bits(r)
            shift, nbits = lo, hi - lo + 1
    ndw = [w for w, era in widths if in_era(t, era)][0] // 32
    dw1 = 0
    for lo, hi, era in FILL.get(fmt, []):
        if in_era(t, era):
            base |= lo
            dw1 |= hi
    return base, shift, 1 << nbits, ndw, dw1


# Bits llvm-mc's assembler writes that the probe word did not, named by the
# field holding them. Its disassembler ignores the field coming back, so
# this direction is the only one that says the fact. Bits no single field
# holds are llvm-mc reading the probe as something else, and the entry goes
# with them.
def pinof(fmt, tgt, pw):
    if pw == 0:
        return ""
    for r, v, era in FMT[fmt][2]:
        hi, lo = bits(r)
        if in_era(tgt, era) and pw & (((1 << (hi - lo + 1)) - 1) << lo):
            return None
    for name, r, era in FMT[fmt][3]:
        if name == "op" or not in_era(tgt, era):
            continue
        hi, lo = bits(r)
        if pw & ~(((1 << (hi - lo + 1)) - 1) << lo) == 0:
            return "%s=0x%02X" % (name, pw >> lo)
    return None


def probe(fmt, tgt):
    if not [1 for r, v, era in FMT[fmt][2] if in_era(tgt, era)]:
        return {}
    base, shift, nop, ndw, dw1 = layout(fmt, tgt)
    out = subprocess.run(["sh", "gen/probe.sh", fmt, tgt, str(base), str(shift),
                          str(nop), str(ndw), str(dw1)],
                         capture_output=True, text=True).stdout
    d = {}
    for line in out.splitlines():
        p = line.split()
        if len(p) < 3 or p[0] != "insn":
            continue
        pw = [int(w[5:]) for w in p if w.startswith("pinw=")]
        pin = pinof(fmt, tgt, pw[0] if pw else 0)
        if pin is None:
            continue
        d[int(p[2].replace("op=", ""), 16)] = ((p[1], pin), "sdst" in p)
    return d


def runs_for(seen):
    out = []
    for op in sorted({o for d in seen.values() for o in d}):
        start = cur = None
        for i, t in enumerate(targets + [None]):
            m = seen[t].get(op) if t else None
            if start is not None and m != cur:
                out.append((start, targets[i - 1], op, cur))
                start = cur = None
            if m is not None and start is None:
                start, cur = t, m
    return sorted(out, key=lambda r: (targets.index(r[0]), r[2]))


def span(era):
    lo, _, hi = era.partition("..") if ".." in era else (era, "", era)
    return (targets.index(lo) if lo else 0,
            targets.index(hi) if hi else len(targets) - 1)


def era_of(a, b):
    if a == 0 and b == len(targets) - 1:
        return ""
    if a == b:
        return targets[a]
    return "%s..%s" % (targets[a], "" if b == len(targets) - 1 else targets[b])


def write(fmt, runs):
    desc, widths, matches, fields = FMT[fmt]
    opw = max(bits(r)[0] - bits(r)[1] + 1 for n, r, e in fields if n == "op")
    pad = max([len(r[3][1]) for r in runs] + [0])
    lo = min(targets.index(r[0]) for r in runs) if runs else 0
    hi = max(targets.index(r[1]) for r in runs) if runs else len(targets) - 1
    cut = []
    for r, v, era in matches:
        a, b = span(era)
        a, b = max(a, lo), min(b, hi)
        if a <= b:
            cut.append((r, v, era_of(a, b)))
    matches = cut
    with open("spec/gcn/%s.spec" % fmt, "w", newline="\n") as f:
        f.write("# Generated from llvm-mc by gen/mkspec.py. Do not edit.\n")
        f.write("# AMDGCN %s\n\n" % desc)
        f.write("isa     gcn\nformat  %s\n" % fmt)
        for w, era in widths:
            f.write(("width   %-24s %s" % (w, "in " + era if era else "")).rstrip() + "\n")
        for r, v, era in matches:
            f.write(("match   %-5s = %-16s %s" % (r, v, "in " + era if era else "")).rstrip() + "\n")
        f.write("source  llvm-mc\n\n")
        for n, r, era in fields:
            f.write(("field   %-7s %-15s %s" % (n, r, "in " + era if era else "")).rstrip() + "\n")
        last = None
        for lo, hi, op, (mnem, pin) in runs:
            if lo != last:
                f.write("\n")
                last = lo
            if lo == hi:
                rng = lo
            elif hi == targets[-1]:
                rng = "%s.." % lo
            else:
                rng = "%s..%s" % (lo, hi)
            tag = ("pin " + pin) if pin else ""
            if pad:
                tag = "%-*s" % (pad + 4, tag)
            line = "insn %-22s op=0x%0*X %s in %-20s %s" % (
                mnem, (opw + 3) // 4, op, tag, rng, BRANCH.get(mnem, ""))
            f.write(line.rstrip() + "\n")
    print("%-7s %3d ranges" % (fmt, len(runs)))


def sift(seen, keep):
    return runs_for({t: {o: m for o, (m, sd) in d.items() if keep(m[0], sd)}
                     for t, d in seen.items()})


def emit(fmt, seen):
    if fmt == "vop3":
        write("vop3", sift(seen, lambda m, sd: not sd))
        write("vop3b", sift(seen, lambda m, sd: sd))
        return
    if fmt in SPLIT:
        child, pred = SPLIT[fmt]
        write(fmt, sift(seen, lambda m, sd: not pred(m)))
        write(child, sift(seen, lambda m, sd: pred(m)))
        return
    write(fmt, sift(seen, lambda m, sd: True))


def kin(fmt):
    if fmt == "vop3":
        return ("vop3", "vop3b")
    if fmt in SPLIT:
        return (fmt, SPLIT[fmt][0])
    return (fmt,)


KID = set(["vop3b"] + [c for c, _ in SPLIT.values()])

want = sys.argv[1:]
for fmt in FMT:
    if fmt in KID:
        continue
    if want and not [k for k in kin(fmt) if k in want]:
        continue
    own = OWNED.get(fmt, ())
    seen = {t: {o: v for o, v in probe(fmt, t).items() if v[0][0] not in own}
            for t in targets}
    emit(fmt, seen)

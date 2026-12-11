#!/bin/sh
# layers.sh -- a front end may not name a host, a host may not name a guest,
# and the IR may not name either. src/xlat sits above the guests and below
# src/dev: it may name every guest, no host and nothing in src/dev, and the
# only part of it a guest may reach back down into is lt_xdis.h.
#
#   sh tests/layers.sh

set -u

bad=0

report() {
    bad=$((bad + 1))
    printf '  %s\n     includes %s, which belongs to %s\n' "$1" "$2" "$3"
}

# scan DIR for an include of HEADER, owned by OWNER
# Every include in src, gathered once. Spawning a grep per check costs more
# than the checking does on a fork-expensive host, so the scan below is all
# shell builtins over this.
LT_IDX=$(grep -rHo --include='*.c' --include='*.h' -E '^[[:space:]]*#include[[:space:]]*["<][A-Za-z0-9_.+-]+\.h[">]' src 2>/dev/null | sed -E 's/:[[:space:]]*#include[[:space:]]*["<]/ /; s/[">]$//')

forbid() {
    dir=$1; hdr=$2; owner=$3
    [ -d "$dir" ] || return 0
    oifs=$IFS; IFS='
'
    for e in $LT_IDX; do
        f=${e%% *}
        case "$f" in "$dir"/*) ;; *) continue ;; esac
        [ "${e##* }" = "$hdr" ] && report "$f" "$hdr" "$owner"
    done
    IFS=$oifs
}

echo "[layers] the IR names no guest and no host"
forbid src/ir   lt_gcn.h  "the AMDGCN guest"
forbid src/ir   lt_ptx.h  "the PTX guest"
forbid src/ir   lt_ttx.h  "the Tensix guest"
forbid src/ir   lt_x86.h  "the x86 host"
forbid src/ir   lt_spv.h  "the SPIR-V host"
forbid src/ir   lt_amd.h  "the AMDGCN host"
forbid src/ir   lt_sfpu.h "the Tensix host"

echo "[layers] a guest names no other guest"
forbid src/fe/gcn  lt_ptx.h  "the PTX guest"
forbid src/fe/ptx  lt_gcn.h  "the AMDGCN guest"
forbid src/fe/gcn  lt_ttx.h  "the Tensix guest"
forbid src/fe/ptx  lt_ttx.h  "the Tensix guest"
forbid src/fe/ttx  lt_gcn.h  "the AMDGCN guest"
forbid src/fe/ttx  lt_ptx.h  "the PTX guest"

echo "[layers] a guest names no host"
for g in gcn ptx sass ttx; do
    forbid "src/fe/$g" lt_x86.h "the x86 host"
    forbid "src/fe/$g" lt_sve.h "the aarch64 host"
    forbid "src/fe/$g" lt_rv.h  "the RV64 host"
    forbid "src/fe/$g" lt_spv.h "the SPIR-V host"
    forbid "src/fe/$g" lt_z.h   "the z host"
    forbid "src/fe/$g" lt_amd.h "the AMDGCN host"
    forbid "src/fe/$g" lt_nvd.h "the NVIDIA host on the card"
    forbid "src/fe/$g" lt_sfpu.h "the Tensix host"
done

echo "[layers] a host names no guest"
for h in x86 sve rv spv z amd nv sfpu; do
    forbid "src/be/$h" lt_gcn.h  "the AMDGCN guest"
    forbid "src/be/$h" lt_ptx.h  "the PTX guest"
    forbid "src/be/$h" lt_sass.h "the SASS guest"
    forbid "src/be/$h" lt_ttx.h  "the Tensix guest"
    forbid "src/be/$h" lt_sas.h  "the SASS assembler"
    forbid "src/be/$h" lt_gas.h  "the AMDGCN assembler"
done

# src/as is text to bytes for one guest ISA. It reads the same tables that
# guest decodes with and it may name nothing else: an assembler that knows
# which host is downstream has stopped being an assembler, and one that
# reaches into a back end for an encoder has two encoders to keep in step.

echo "[layers] an assembler names no host"
for a in sass amd; do
    forbid "src/as/$a" lt_x86.h  "the x86 host"
    forbid "src/as/$a" lt_sve.h  "the aarch64 host"
    forbid "src/as/$a" lt_rv.h   "the RV64 host"
    forbid "src/as/$a" lt_spv.h  "the SPIR-V host"
    forbid "src/as/$a" lt_z.h    "the z host"
    forbid "src/as/$a" lt_amd.h  "the AMDGCN host"
    forbid "src/as/$a" lt_nv.h   "the NVIDIA host"
    forbid "src/as/$a" lt_nvd.h  "the NVIDIA host on the card"
    forbid "src/as/$a" lt_sfpu.h "the Tensix host"
    forbid "src/as/$a" lt_vk.h   "the Vulkan runtime"
done

echo "[layers] an assembler names no guest but its own"
forbid src/as/sass lt_gcn.h "the AMDGCN guest"
forbid src/as/sass lt_ptx.h "the PTX guest"
forbid src/as/sass lt_ttx.h "the Tensix guest"
forbid src/as/amd  lt_sass.h "the SASS guest"
forbid src/as/amd  lt_sas.h  "the SASS assembler"
forbid src/as/amd  lt_ptx.h  "the PTX guest"
forbid src/as/amd  lt_ttx.h  "the Tensix guest"

echo "[layers] an assembler names no part of src/xlat and no IR"
for a in sass amd; do
    forbid "src/as/$a" lt_xlat.h "the translation driver"
    forbid "src/as/$a" lt_xsto.h "the translation store"
    forbid "src/as/$a" lt_ir.h   "Lingua"
done

echo "[layers] the IR names no assembler"
forbid src/ir lt_sas.h "the SASS assembler"
forbid src/ir lt_gas.h "the AMDGCN assembler"

echo "[layers] src/xlat names no host"
for h in lt_x86 lt_sve lt_rv lt_spv lt_z lt_amd lt_nv lt_nvd lt_sfpu lt_vk; do
    forbid src/xlat "$h.h" "a host"
done

echo "[layers] src/xlat names nothing in src/dev"
for d in lt_dev lt_hsa lt_tdev lt_ent lt_arena lt_reg lt_pci lt_dvc lt_kfd lt_laene; do
    forbid src/xlat "$d.h" "the virtual device"
done

echo "[layers] a guest reaches no further into src/xlat than block discovery"
for g in gcn ptx sass ttx; do
    forbid "src/fe/$g" lt_xlat.h "the translation driver"
    forbid "src/fe/$g" lt_xsto.h "the translation store"
done

echo "[layers] the IR and the hosts name no part of src/xlat"
for x in lt_xdis lt_xsto lt_xlat; do
    forbid src/ir "$x.h" "src/xlat"
    for h in x86 sve rv spv z amd nv sfpu; do
        forbid "src/be/$h" "$x.h" "src/xlat"
    done
done

echo "[layers] src/xlat names the guests, which is what it is for"
grep -hoE '#include "lt_(gcn|ptx|sass|ttx)\.h"' src/xlat/*.c include/lt_xlat.h 2>/dev/null     | sort -u | sed 's/^/  /'

echo "[layers] nothing outside src/dev names the device"
for d in lt_dvc lt_kfd lt_dev lt_hsa lt_tdev lt_ent lt_arena lt_reg lt_noc lt_laene; do
    for x in src/core src/elf src/fe src/as src/ir src/xlat src/be src/why \
             src/obs src/dbg src/mm; do
        forbid "$x" "$d.h" "the virtual device"
    done
done

echo "[layers] src/blas names the device, which predates the rule and is not new work"
grep -hoE '#include "lt_(dev|ent|hsa|tdev|arena|kfd|dvc)\.h"' src/blas/*.c 2>/dev/null \
    | sort -u | sed 's/^/  exception: src\/blas /'

echo "[layers] dev/ioc names dev/core and nothing else in dev"
for d in lt_dev lt_hsa lt_tdev lt_ent lt_arena; do
    forbid src/dev/ioc "$d.h" "dev/api"
done

echo "[layers] dev/api names dev/core and nothing else in dev"
forbid src/dev/api lt_kfd.h "dev/ioc"

echo "[layers] dev/core names nothing in dev"
for d in lt_kfd lt_dev lt_hsa lt_tdev lt_ent lt_arena lt_reg lt_pci; do
    forbid src/dev/core "$d.h" "another surface of the device"
done

echo "[layers] dev/laene names dev/core and nothing else in dev"
for d in lt_kfd lt_dev lt_hsa lt_tdev lt_ent lt_arena lt_reg lt_pci; do
    forbid src/dev/laene "$d.h" "another surface of the device"
done

echo "[layers] the rest of dev does not name laene"
for x in core ioc api reg pci; do
    forbid "src/dev/$x" lt_laene.h "dev/laene"
done

echo "[layers] dev/reg names dev/core and nothing else in dev"
for d in lt_kfd lt_dev lt_hsa lt_tdev lt_ent lt_arena lt_pci; do
    forbid src/dev/reg "$d.h" "another surface of the device"
done

echo "[layers] dev/pci names dev/core, dev/reg and nothing else in dev"
for d in lt_kfd lt_dev lt_hsa lt_tdev lt_ent lt_arena; do
    forbid src/dev/pci "$d.h" "another surface of the device"
done

# A BAR is the register file's front door, so the routing goes one way and
# dev/reg still may not name the function above it.
echo "[layers] dev/pci reaches dev/reg, because that is what a BAR decodes to"
grep -hoE '#include "lt_reg\.h"' src/dev/pci/*.h src/dev/pci/*.c 2>/dev/null     | sort -u | sed 's/^/  /'

echo "[layers] dev/pci reaches the NoC, which is what a window is for"
grep -hoE '#include "lt_noc\.h"' src/dev/pci/*.h src/dev/pci/*.c 2>/dev/null     | sort -u | sed 's/^/  /'

echo "[layers] dev/ioc, dev/api and dev/reg do not name the NoC"
for x in ioc api reg; do
    forbid "src/dev/$x" lt_noc.h "dev/core"
done

echo "[layers] dev/ioc and dev/api do not name the register file or the function"
forbid src/dev/ioc lt_reg.h "dev/reg"
forbid src/dev/api lt_reg.h "dev/reg"
forbid src/dev/ioc lt_pci.h "dev/pci"
forbid src/dev/api lt_pci.h "dev/pci"

echo "[layers] src/dev names both sides, which is what it is for"
grep -hoE '#include "lt_(gcn|ptx|sass|ttx|x86|sve|rv|spv|z|amd|nvd|sfpu)\.h"' src/dev/*/*.c 2>/dev/null \
    | sort -u | sed 's/^/  /'

# ---- Pythia asks, the tree does not ask Pythia ------------------------------
#
# The probe apparatus reads the tree and the card. Nothing goes back the other
# way except through the spec rows a person writes from what it found, so a
# build that reached into pythia/ would be a translator whose behaviour changed
# with what was last probed. A citation is the one exception, since naming the
# probe that established a fact is what a citation is for.
#
# tables/ is not scanned, since it says whatever its spec says, and where a
# spec may name a path is spec/SOURCES.md's question rather than this one's.

echo "[layers] nothing in the library reaches into pythia"
pyt=$(grep -rn --include='*.c' --include='*.h' 'pythia/' \
        src include tests 2>/dev/null | grep -vE '\* per .* pythia/')
if [ -n "$pyt" ]; then
    printf '%s\n' "$pyt" | sed 's/^/  /'
    printf '     pythia is evidence for a spec row, not something the tree runs\n'
    bad=$((bad + $(printf '%s\n' "$pyt" | wc -l)))
else
    echo "  clean"
fi

# ---- The library names no particular input ----------------------------------
#
# A translator that knows the name of the thing it is translating has stopped
# being a translator. This is here because it went wrong: code once landed that
# only let one DLL and the kernels already in obj/corpus through, and a green
# run said nothing was amiss. The corpus is a sample, not the set of things
# that must work, so src may not name a member of it.
#
# The list is derived from what is on disk rather than typed here, so it grows
# with the corpus and there is no list to forget to update.

echo "[layers] the SM comes from the image, not from the source"
sm=$(grep -rnoE 'LT_S_SM[0-9]+' src tools pythia 2>/dev/null | grep -v '^src/fe/sass/lt_sass.c:')
if [ -n "$sm" ]; then
    printf '%s
' "$sm" | sed 's/^/  /'
    printf '     lt_stgt reads it out of e_flags; nothing else may name one
'
    bad=$((bad + $(printf '%s
' "$sm" | wc -l)))
else
    echo "  clean"
fi

# Latimer is the machine. It does what qemu did, it does not sit inside qemu
# or anything else, and no part of it may reach for another emulator. This is
# a rule rather than a habit because a design document once said level 4 was a
# qemu device, and the only way to find out the code was clean was to read it.

echo "[layers] Latimer depends on no other emulator"
emu=$(grep -rlniE 'qemu|virtualbox|bochs|gem5|dynamorio'         src include tools gen pythia tables spec tests Makefile 2>/dev/null \
      | grep -v '^tests/layers.sh$')
if [ -n "$emu" ]; then
    printf '%s
' "$emu" | sed 's/^/  /'
    printf '     Latimer is the machine; nothing here may name another one
'
    bad=$((bad + $(printf '%s
' "$emu" | wc -l)))
else
    echo "  clean"
fi

echo "[layers] the library names no artefact"
art=$(grep -rnoE '"[A-Za-z0-9_./+-]+\.(cubin|ptx|hsaco|sass|cu|elf|bin|kd)"' \
        src/ 2>/dev/null)
if [ -n "$art" ]; then
    printf '%s\n' "$art" | sed 's/^/  /'
    printf '     src takes bytes, not filenames\n'
    bad=$((bad + $(printf '%s\n' "$art" | wc -l)))
fi

echo "[layers] the library names no corpus or test case"
names=$({ ls obj/corpus tests tests/kernels 2>/dev/null; } \
        | sed 's/\.[^.]*$//' | awk 'length($0) >= 4' | sort -u)
if [ -n "$names" ]; then
    pat=$(printf '%s\n' "$names" | sed 's/[].[^$\*+?(){}|/-]/\&/g' \
          | tr '\n' '|' | sed 's/|$//')
    cor=$(grep -rnoE "\"([A-Za-z0-9_./+-]*/)?($pat)(\.[A-Za-z0-9]+)?\"" \
            src/ 2>/dev/null)
    if [ -n "$cor" ]; then
        printf '%s\n' "$cor" | sed 's/^/  /'
        printf '     the corpus is a sample, not the set of things that must work\n'
        bad=$((bad + $(printf '%s\n' "$cor" | wc -l)))
    else
        echo "  clean against $(printf '%s\n' "$names" | wc -l | tr -d ' ') names"
    fi
fi

echo "[layers] the emulator names no host"
for h in lt_x86.h lt_sve.h lt_rv.h lt_spv.h lt_z.h lt_amd.h lt_nvd.h lt_sfpu.h; do
    forbid src/emu "$h" "a host"
done

echo "[layers] nothing in the library names the emulator"
for d in src/core src/elf src/fe src/ir src/xlat src/be src/as src/why src/obs \
         src/dbg src/dev/api src/dev/ioc src/dev/reg src/dev/pci src/dev/laene \
         src/mm src/blas; do
    forbid "$d" lt_emu.h "the emulator"
done
echo "[layers] dev/core names the emulator, an engine a device can be backed by"

# A shared library loaded at run time is a platform name rather than an input,
# so those are allowed, but only the ones written down here. Adding one is then
# a deliberate act and not somewhere for a particular program to creep back in.
echo "[layers] a shared library loaded at run time is declared here"
for d in $(grep -rhoE '"[^"]*\.(dll|dylib|so|so\.[0-9]+)"' src/ 2>/dev/null \
           | tr -d '"' | sed 's|.*[\\/]||' | sort -u); do
    case "$d" in
    vulkan-1.dll|libvulkan.so.1) echo "  $d, the Vulkan loader" ;;
    nvcuda.dll|libcuda.so.1) echo "  $d, the NVIDIA driver a card-backed device runs through" ;;
    libamdhip64.so) echo "  $d, the HIP runtime a card-backed device runs through" ;;
    *) printf '  %s\n     not declared in layers.sh\n' "$d"; bad=$((bad + 1)) ;;
    esac
done

if [ "$bad" -eq 0 ]; then
    echo "layers: clean"
    exit 0
fi
printf 'layers: %s violation(s)\n' "$bad"
exit 1

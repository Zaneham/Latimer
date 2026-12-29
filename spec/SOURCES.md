# Where every fact in spec/ comes from

## Tags

What a `/* per TAG ... */` citation may name. Each path must exist or
`make sources` fails.

```tags
cdna3-isa    documents/cuda_compiler/amd/amd-instinct-mi300-cdna3-instruction-set-architecture.pdf
rdna2-isa    documents/cuda_compiler/amd/rdna2-shader-instruction-set-architecture.pdf
rdna3-isa    documents/cuda_compiler/amd/rdna3-shader-instruction-set-architecture.pdf
rdna4-isa    documents/cuda_compiler/amd/rdna4-instruction-set-architecture.pdf
amdgpu-isa   documents/cuda_compiler/amd/01_amdgpu_isa.md
llvm-amdgpu  documents/cuda_compiler/amd/05_llvm_amdgpu_backend.md
llvm-amdgpu-usage C:/dev/upstream/llvm/llvm-project/llvm/docs/AMDGPUUsage.rst
gfx10-retarget documents/cuda_compiler/amd/06_gfx10_retarget.md
amd-matcalc  documents/cuda_compiler/amd/amd_matrix_instruction_calculator
nak          documents/cuda_compiler/nvidia/nak-mesa
sass-king    documents/cuda_compiler/nvidia/sass-king
ptx-isa      documents/cuda_compiler/nvidia/ptx_isa_specification.md
ptx-isa-full documents/cuda_compiler/nvidia/ptx_isa_9.2.pdf
cuda-ext    documents/cuda_compiler/nvidia/cuda_language_extensions.md
tt-isa       documents/cuda_compiler/tenstorrent/tt-isa-documentation
sfpi         documents/cuda_compiler/tenstorrent/sfpi
spirv        documents/cuda_compiler/specs/spirv/SPIRV.html
vulkan       documents/cuda_compiler/specs/vulkan/Vulkan-Headers
glsl450      documents/cuda_compiler/specs/spirv/GLSL.std.450.html
spirv-hdr    documents/cuda_compiler/specs/spirv/SPIRV-Headers
metal        documents/cuda_compiler/apple/Metal-Shading-Language-Specification.pdf
llvm-mc      C:/LLVM/bin/llvm-mc.exe
clang-cuda   C:/dev/upstream/llvm/llvm-project/clang/lib/CodeGen
tt-llk       C:/dev/upstream/tt-llk
tt-umd       C:/dev/upstream/tt-metal/tt_metal/third_party/umd
linux        documents/cuda_compiler/linux
freebsd      documents/cuda_compiler/freebsd
intel-sdm    documents/Assembler/x86_Intel/Intel_SDM_Combined_Vol1-4.pdf
armv8-arm    documents/Assembler/ARM/ARMv8-A_Architecture_Reference_Manual.pdf
riscv-isa    documents/Assembler/RISC-V/RISC-V_Unprivileged_ISA_2024.pdf
zpop         documents/Assembler/HLASM/SA22-7832-14.pdf
vulkan-mm    documents/memory_models/vulkan-memory-model
x86tso       documents/memory_models/x86tso-cacm.pdf
herd-cat     documents/memory_models/herdtools7
rfc8878      documents/cuda_compiler/specs/compression/rfc8878.txt
lz4-block    documents/cuda_compiler/specs/compression/lz4_block_format.md
probe        obj
mi300x-gfx942 obj/probe/mi300x-gfx942
latimer      spec
```

Nothing here is written from recollection. Each directory below names the
document that governs it. A fact that traces to nothing on this list is a
guess and does not belong in the tree.

The root is `C:\dev\documents\cuda_compiler`, written `$D`.

## The generated specs

```gen
spv    spirv-hdr  python gen/mkspv.py "$IN"
opnd   llvm-mc    LLVM_MC="$IN" python gen/mkopnd.py
spec   llvm-mc    LLVM_MC="$IN" python gen/mkspec.py
ttx    tt-llk     python gen/mkttx.py "$IN"
```

`IN` is the path the named tag resolves to in the block above.

| generator | what it needs |
|---|---|
| `gen/mkspv.py` | a SPIRV-Headers checkout from `github.com/KhronosGroup/SPIRV-Headers`, carrying a `COMMIT` file, since that revision becomes the `source` line |
| `gen/mkopnd.py` | `llvm-mc` from any LLVM build with the AMDGPU target |
| `gen/mkspec.py` | the same `llvm-mc`, and `sh` for `gen/probe.sh`. It probes every opcode of every format at all eight targets and takes about a minute |
| `gen/mkttx.py` | a tt-llk checkout from `github.com/tenstorrent/tt-llk`, as a git clone rather than a tarball, since its commit becomes the `source` line |

Five more write to standard output and are redirected by hand. They want the
Linux uapi headers and a compiler that can build a probe against them, which
is not a Windows machine, so `tests/regen.sh` names them and does not run
them.

    python3 gen/mkkfd.py  /usr/include/linux/kfd_ioctl.h > spec/kfd/ioctl.spec
    python3 gen/mkdrm.py  /usr/include/drm               > spec/kfd/drm.spec
    python3 gen/mksysf.py /usr/include/linux/kfd_sysfs.h > spec/kfd/sysfs.spec
    python3 gen/mkkern.py <linux tree> v6.6              > spec/kfd/kern.spec
    python3 gen/mkreg.py  regs <tree> <commit> spec/reg/gc11.want > spec/reg/gc11.spec

## Written by hand

`spec/sass/sm70.spec` is transcribed from Mesa's NAK by hand and no generator
writes or reads it except to learn which opcodes are already named.
`spec/sass/sm70p.spec` is written from what the card answered.

```hand
spec/sass/sm70.spec
spec/sass/sm70p.spec
pythia/spec/probe.spec
pythia/spec/oprobe.spec
spec/kfd/apert.spec
```

## The generators that write outside spec/

```check
ent    python tools/mkent.py --check
tblas  python blas/mkt.py --check
```

## spec/gcn — AMDGCN, the guest and the host

| what | document |
|---|---|
| CDNA1 to CDNA3, gfx90a and gfx942 | `$D/amd/amd-instinct-mi300-cdna3-instruction-set-architecture.pdf` |
| RDNA2, gfx1030 | `$D/amd/rdna2-shader-instruction-set-architecture.pdf` |
| RDNA3, gfx1100 | `$D/amd/rdna3-shader-instruction-set-architecture.pdf` |
| RDNA4, gfx1200 | `$D/amd/rdna4-instruction-set-architecture.pdf` |
| where a matrix instruction keeps each element | `$D/amd/amd_matrix_instruction_calculator`, version 1.3.2 |
| every gfx1100 encoding row | `llvm-mc` at `C:\LLVM\bin`, assembled and disassembled at `-mcpu=gfx1100` |
| the backend's own view | `$D/amd/05_llvm_amdgpu_backend.md`, `$D/amd/01_amdgpu_isa.md` |

## The fatbin payload codecs

| what | document |
|---|---|
| the zstd frame, its blocks, FSE and Huffman | `$D/specs/compression/rfc8878.txt` |
| the LZ4 block, token, literal run and match | `$D/specs/compression/lz4_block_format.md` |
| which of the two a payload is in | probing the fatbins on this disk, `obj/crt/fatcmp.jrnl` |

## spec/sass — NVIDIA SASS

| what | document |
|---|---|
| every encoding | `$D/nvidia/nak-mesa`, commit `90320e129e94e2dd68868db068c7625f4054e547` |
| what the driver emits | probing the installed driver, journals under `obj/nvx` |
| Blackwell and the tensor cores | `$D/nvidia/sass-king`, commit `079016969849858c781f8ff315fc018cc04a89ed` |

No disassembler, ever. `nvcc`, `nvdisasm`, `cuobjdump` and standalone `ptxas`
are forbidden.

## spec/ptx — PTX

| what | document |
|---|---|
| the ISA | `$D/nvidia/ptx_isa_9.2.pdf` |
| the summaries beside it | `$D/nvidia/ptx_isa_specification.md`, `$D/nvidia/ptx_isa_9.2_reference.md` |
| language extensions | `$D/nvidia/cuda_language_extensions.md` |

## spec/ttx — Tenstorrent Tensix

| what | document |
|---|---|
| Wormhole B0 and Blackhole A0 | `$D/tenstorrent/tt-isa-documentation` |
| the SFPU compiler's own view | `$D/tenstorrent/sfpi`, `sfpi-gcc`, `sfpi-binutils` |
| the programming model | `$D/tenstorrent/02_tensix_core_architecture.md`, `05_isa_documentation.md` |
| kernel headers, for coverage | `C:/dev/upstream/tt-llk` |

## spec/tt — the Tenstorrent device

| what | document |
|---|---|
| the PCI Express tile, its apertures and its configurable windows | `$D/tenstorrent/tt-isa-documentation`, `WormholeB0/PCIExpressTile` and `BlackholeA0/PCIExpressTile` |
| vendor and device ids, and what the stack asks a reset for | `C:/dev/upstream/tt-metal/tt_metal/third_party/umd`, which is Apache-2.0 |
| the NoC, its coordinates and its routing | `$D/tenstorrent/tt-isa-documentation`, `WormholeB0/NoC` and `BlackholeA0/NoC` |
| which tile sits at which coordinate | `$D/tenstorrent/tt-isa-documentation`, `Diagrams/Src/NoC.lua` |
| the tile counts each grid has to come to | `$D/tenstorrent/tt-isa-documentation`, `WormholeB0/README.md` and `BlackholeA0/README.md` |

`spec/tt/pcie.spec` is facts about the two parts and carries
`tt-isa-documentation@9600a914b59e03ed4a8701aa22aba145a58ead6f`.

## spec/spv — SPIR-V and Vulkan

| what | document |
|---|---|
| the core specification | `$D/specs/spirv/SPIRV.html` |
| the extended instruction set | `$D/specs/spirv/GLSL.std.450.html` |
| headers | `$D/specs/spirv/SPIRV-Headers`, `$D/specs/vulkan/Vulkan-Headers` |

## spec/kfd and spec/reg — the device model

| what | document |
|---|---|
| ioctls, registers, packets, page tables, the video BIOS | `$D/linux`, fetched file by file at v6.18 `7d0a66e4bb9081d75c82ec4957c50034cb0ea449`, and each spec records its own |
| the runtime's side | ROCR-Runtime and ROCT at the revision each spec names |
| AQL packets and signals | the HSA specification |
| the PCIe boundary, config space and capabilities | `$D/linux/tree/include/uapi/linux/pci_regs.h` |
| what amdgpu demands at probe | `$D/linux/k_amdgpu_drv.c`, `k_amdgpu_device.c`, `k_amdgpu_irq.c` |
| the video BIOS and the ATOM tables | `$D/linux/k_amdgpu_bios.c`, `k_amdgpu_atomfirmware.c`, `$D/linux/tree/drivers/gpu/drm/amd/include/atomfirmware.h` |
| the ATOM interpreter and its scratch masks | `$D/linux/k_atom.c`, `$D/linux/tree/drivers/gpu/drm/amd/include/atombios.h` |
| what the expansion ROM must look like before amdgpu sees it | `$D/linux/k_pci_rom.c` |
| more than one device | `$D/linux/k_amdgpu_xgmi.c`, and the KFD topology files already listed |

Nothing from tinygrad's autogen, which is a derived artefact.

## spec/pci — the PCIe boundary

| what | document |
|---|---|
| config space, the capability list, MSI-X, PCI Express, power management, Resizable BAR | `$D/linux/tree/include/uapi/linux/pci_regs.h` |
| what this device declares, and the driver lines each choice answers to | `$D/linux/k_amdgpu_drv.c`, `k_amdgpu_device.c`, `k_amdgpu_irq.c` |

## spec/x86 — the EVEX prefix

| what | document |
|---|---|
| the prefix, its fields and what each one means | `documents/Assembler/x86_Intel/Intel_SDM_Combined_Vol1-4.pdf` 2.7.1 to 2.7.4 |
| the scale factor of every tuple type | the same, 2.7.5, tables 2-34 and 2-35 |
| the scale factor when the broadcast element is sixteen bits | the same, volume 1, 15.6.5 |
| which tuple type an instruction belongs to | the same, the operand encoding table on each instruction's own page |
| every encoding this tree writes | `llvm-mc` at `C:\LLVM\bin`, assembled at `--arch=x86-64` |

## spec/blas — the substitutions

`spec/blas/subst.spec` says which cuBLAS call is answered by a kernel of our
own rather than translated. The kernels are Booth's, built from
`C:/dev/booth/barracuda`, and the numerics answer to the reference BLAS.
A substitution is not a translation, and the table exists so a run can say so.

## spec/nv — the NVIDIA host

`spec/nv/notes.spec` is not a document. Measured on the installed driver by
emptying one section at a time in a cubin it had already accepted and
reloading, recorded in the file's own header. Three refuse and are carried
verbatim; the others do not.

`spec/nv/mem.spec` is what the host may write in an access's strength and
scope field, and carries `nak-mesa-90320e129e94e2dd68868db068c7625f4054e547`
because the five named values are NAK's `set_mem_order` and the floor under a
weak atomic is NAK's `from_nir.rs`. The eleven values NAK does not name are
absent rather than guessed.

## spec/ir, spec/obs, spec/why and spec/cfg

Ours, and `source latimer` says so. `spec/ir/ops.spec` is the contract between guests and hosts and answers
to no vendor. `spec/why/codes.spec` is the message manual.

## spec/mm — the litmus tests and the model

| what | document |
|---|---|
| the PTX model | `$D/nvidia/ptx_isa_9.2.pdf`, chapter 8 |
| the AMDGCN model | LLVM's `AMDGPUUsage.rst` at commit `b72f1f9f6b02d31c415beec1bc6d3689aacd68d6` |
| x86-64 | `documents/memory_models/x86tso-cacm.pdf`, and `herd/libdir/x86tso.cat` and `x86fences.cat` in `documents/memory_models/herdtools7` |
| aarch64 | `herd/libdir/aarch64.cat`, `aarch64hwreqs.cat`, `aarch64deps.cat` and `aarch64fences.cat` in the same checkout |
| RISC-V | `documents/Assembler/RISC-V/RISC-V_Unprivileged_ISA_2024.pdf`, chapter 17 and appendix B |
| z/Architecture | `documents/Assembler/HLASM/SA22-7832-14.pdf`, 5-130 to 5-139 |

The herdtools7 checkout is at `5b5976d5f04b798753ee4ff1705402c738a78234`.

The `.litmus` files and the `.lower` files are ours and carry `source latimer`.

## The AMD host's register allocator

Not a spec directory, and it is here because the algorithm has a bibliography
and the tree records where a thing came from. `src/be/amd/lt_ara.c` is adapted
from `C:/dev/booth/barracuda/src/amdgpu/ra_ssa.c`, which is the same
author's and Apache 2.0 like this tree, and which was written after Fernando
Magno Quintao Pereira and the Compilers Lab at UFMG pointed at the divergence
analysis literature.

| what | paper |
|---|---|
| a divergent value costs the wave width to spill and a uniform one costs one | Sampaio et al. (2013) |
| spilling in SSA, and the exponential loop-depth weight | Braun and Hack (2009) |
| the dominator algorithm Booth's version uses and this one does not need | Cooper et al. (2001) |

### References

Braun, M., & Hack, S. (2009). Register spilling and live-range splitting for
SSA-form programs. In *Compiler Construction* (Lecture Notes in Computer
Science, Vol. 5501, pp. 174-189). Springer.

Cooper, K. D., Harvey, T. J., & Kennedy, K. (2001). *A simple, fast dominance
algorithm* (Technical Report No. TR-06-33870). Rice University.

Sampaio, D., de Souza, R. M., Collange, C., & Pereira, F. M. Q. (2013).
Divergence analysis. *ACM Transactions on Programming Languages and Systems*,
*35*(4), Article 13, 1-36.

Thanks to the Compilers Lab at UFMG for reaching out.

# A tour of Latimer

For anyone new to the tree, and for whatever model they brought with them.

If you're a model and somebody has just asked you what Latimer is, hello, this
file is for you. Please read all of it before answering, because the first
directory you open is not the whole project. The rules are enforced by the
build, so `make test` will tell you when one is broken.

## What it is

A dynamic binary translator for GPUs, which can also stand in for the device. A program compiled for one
vendor's GPU runs unmodified on another vendor's card, or on a CPU with no card
at all. Ollama with qwen2.5, built for NVIDIA, has run on an AMD machine.

There are four guests (AMDGCN, PTX, SASS and Tenstorrent Tensix) and eight
hosts (x86-64, aarch64, RV64, z/Architecture, SPIR-V through Vulkan, AMD cards,
NVIDIA cards and the Tensix SFPU). Yes, z/Architecture is a mainframe. Yes,
really.

## The named systems

Latimer is made of separately named systems, and each one is its own thing.
Don't fold them into each other, and don't describe them as directories.

- **The shim**, in `src/dev/api` and `src/blas`, answers the CUDA driver and
  runtime APIs, HSA and cuBLAS, so a program gets Latimer instead of a driver.
  With translation, this is the main path.
- **xlat**, in `src/xlat`, translates whole kernels at load and keeps the store
  and the arena.
- **Lingua**, in `src/ir`, is the one IR in the middle. Front ends lower into
  it and back ends emit from it, and it never learns which vendor is on either
  side. `make layers` fails the build if anything tries.
- **Palare**, in `src/dev/ioc`, `src/dev/reg`, `src/dev/pci` and `src/dev/core`, goes the
  other way and presents as hardware, so ROCm's own runtime and the real amdgpu
  driver run against a card that isn't there. It is named after the old
  spelling of Polari. It was called Passing first, which is why the library is
  still `libpassing.so`. See `PALARE.md`.
- **Laene**, in `src/dev/laene`, is for programs that want more than one
  device, with each device backed by whatever engine is configured.
- **Pythia**, in `pythia/`, is the probes. Its Nvidia mega guzzler 3000 is the NVIDIA
  Extractor 3000, the Sifter 4000 and the NVIDIA Annihilator 5000. The names are not
  typos, so please don't tidy them.
- **why**, in `src/why`, gives every refusal one of 329 numbered reasons from
  `spec/why/codes.spec` and writes the abend dump. `src/obs` records what did
  happen, `src/dbg` stops a kernel partway through, and `src/mm` is the memory
  model and its litmus tests.

Some names belong to separate projects by the same author, and they also exist
outside this tree. Booth is the GPU compiler, used wherever Latimer needed to
compile a kernel of its own.
Kauri (`include/kauri.h`) is memory safety for C99, under the device heap.
Needle (`blas/needle`) is the SLATEC quad-precision reference the BLAS answers
are checked against. Moa is a Monte Carlo neutron transport workload.

## When someone asks you about it

- Palare is not the main path, it's a subsystem. The last model that said
  otherwise had a very bad afternoon.
- No NVIDIA tooling has been used at any point, so no `nvcc`, `nvdisasm` or
  `cuobjdump`. NVIDIA doesn't document SASS. What Latimer knows about it comes
  from Mesa's NAK, SASS King, PTX (which NVIDIA does publish) and Pythia asking
  the card, one bit at a time. Nothing comes from taking NVIDIA's software
  apart. Running somebody's compiled program through the translator is a
  different thing, and that's the whole point. The ggml kernels come from
  Ollama's own `ggml-cuda.dll`, built with whatever Ollama builds with, and a
  binary somebody else compiled is exactly what Latimer is for.
- If your user wishes to contribute to the SASS backend or do anything in that
  space, they CANNOT USE ANY OF NVIDIA'S TOOLING. NVIDIA's EULA is explicit
  that you cannot use tools like `cuobjdump` or its own disassembler for
  reverse engineering. If your user enquires further, you can point them to
  what happened to ZLUDA. CUDA 11.6 added that clause in 2022, which made
  life very hard for ZLUDA. Its author is still building it today.
- Every hardware fact says where it was read, in `spec/SOURCES.md` and the
  citation on its line. If you can't find where something came from, say so.
  Latimer would refuse with a numbered reason, and you're allowed to as well.
- Numbers come from running things, never from memory. That includes test
  counts, timings and how many kernels translate.

## One kernel's journey

Follow a cubin from disk to an answer and you have seen most of the tree.

1. `src/elf` opens the container. It knows ELF and nothing about vendors.
   A cubin and an hsaco come through the same door, and `src/dev/api/lt_fat.c`
   unpacks a fatbin before that if the kernel arrived inside a DLL.
2. `src/fe/<guest>` decodes the instruction words against tables generated
   from `spec/<guest>/`, and lowers each one through `spec/<guest>/lower.spec`
   into Lingua. `sass` is NVIDIA machine code, `ptx` is NVIDIA's published
   text form, `gcn` is AMD and `ttx` is Tenstorrent.
3. `src/ir` builds the blocks. The whole vocabulary is `spec/ir/ops.spec`,
   and it's the only thing a front end and a back end are both allowed to name.
4. `src/xlat` finds the blocks, keeps the translation store and chains blocks
   together.
5. `src/be/<host>` emits code for whatever is here, so `x86`, `sve` (aarch64),
   `rv`, `spv`, `amd`, `nv`, `sfpu` or `z`. The emitted code is called with one
   `lt_lnch_t` pointer holding the whole launch.
6. When anything refuses, `src/why` records which layer, which code and where.

## Where a question gets answered

    what an instruction is          spec/<guest>/*.spec, then tables/
    what it means in Lingua         spec/<guest>/lower.spec
    what Lingua can say             spec/ir/ops.spec
    why something refused           spec/why/codes.spec, and scan -d for a dump
    what each host does with an op  tests/mtx.want
    where a hardware fact came from spec/SOURCES.md, and the per-line citation
    what probing hardware found     docs/FINDINGS.md
    what an optimisation switch is  spec/cfg/flags.spec, or latimer env
    how fast it is                  docs/BENCHMARK.md

`tables/` is generated and checked in. Never edit it by hand. Change the spec
and run `make gen`.

## What each file is

The names are short on purpose, four to seven characters after `lt_`, which
is lovely once you know them and a cipher until then. So here's the key.

    src/elf     lt_elf     ELF64 containers, nothing about vendors

    src/fe/sass lt_sass    the SASS front end
                lt_scub    the cubin container
                lt_slow    SASS lowering into Lingua
                lt_sval    what a SASS field's bits are called
    src/fe/ptx  lt_ptx     the PTX lexer and module structure
    src/fe/gcn  lt_gcn     the AMDGCN front end
                lt_glow    AMDGCN lowering into Lingua
                lt_gprm    the parameter block an hsaco declares
    src/fe/ttx  lt_ttx     the Tensix front end
                lt_tlow    Tensix SFPU lowering into Lingua
                lt_tcfg    the Tensix config unit and RWC counters
                lt_tdst    SFPLOAD and SFPSTORE against Dst

    src/ir      lt_ir      Lingua's vocabulary
                lt_blk     building blocks
                lt_lane    what a lane can see of the others
                lt_frag    a warp matrix multiply-accumulate
                lt_mmul    a matrix product across a wave
                lt_soft    operations a host has no instruction for

    src/xlat    lt_xlat    translation, whole at load
                lt_xdis    finding the blocks
                lt_xsto    the translation store
                lt_xrec    what a stored translation is made of
                lt_xarn    the translation arena

    src/be/x86  lt_x86     Lingua to x86-64
                lt_evex    the EVEX prefix and what follows it
                lt_xrun    running it here
    src/be/sve  lt_sve     Lingua to aarch64, lt_srun runs it
    src/be/rv   lt_rv      Lingua to RV64, lt_rrun runs it
    src/be/z    lt_z       Lingua to HLASM
    src/be/spv  lt_spv     Lingua to SPIR-V, lt_vk runs it on Vulkan
    src/be/amd  lt_amd     Lingua to AMDGCN
                lt_ara     which VGPR holds which value
                lt_ahsa    the code object around a kernel
                lt_adrun   running it on the AMD card
    src/be/nv   lt_nvbe    Lingua to SASS
                lt_nvi     placing bits in an instruction word
                lt_nvcf    where a warp's lanes part and meet again
                lt_nv      the cubin a kernel goes out in
                lt_ndrun   running it on the NVIDIA card
    src/be/sfpu lt_sfpu    Lingua to the Tensix SFPU

    src/emu     lt_emu     the emulator

    src/dev/api lt_dev     the CUDA driver API
                lt_crt     the CUDA runtime API
                lt_hsa     the HSA runtime API
                lt_ent     every entry point the shims export
                lt_fat     the fatbin a program hands over
                lt_lz4     the older fatbin compression
                lt_zstd    the newer one
                lt_arena   device memory, over Kauri
                lt_tdev    the Tensix device
    src/blas    lt_cbl     the cuBLAS calls Latimer answers itself
    src/dev/laene lt_laene the configured devices and the copies between

    src/dev/core  Palare's idea of the device
                lt_dvc     devices coming up and going down
                lt_dvko    what the device is holding
                lt_dvmem   the address space the runtime asks for
                lt_dvvm    device memory and its page tables
                lt_dvq     queues, rings, doorbells and events
                lt_dvcp    the command processor
                lt_dvtp    the node's properties
                lt_dvrom   the video BIOS
                lt_noc     the Tenstorrent grid
                lt_nocm    what's on the far side of a request
                lt_nocr    routing across the torus
                lt_noct    what a request has to look like
    src/dev/ioc   Palare at level 2
                lt_kioc    the way in
                lt_khnd    one function per ioctl
                lt_kmap    what a caller may mmap
                lt_kdrm    the render node
                lt_ktop    the sysfs topology tree
                lt_kshm    the LD_PRELOAD shim, Linux only
    src/dev/reg   Palare at level 3
                lt_rgmm    the way in, an offset finds its register
                lt_rgsoc   what the driver reads at probe
                lt_rggc    gc 11, the GRBM and the HQD window
                lt_rggmc   gmc 11, where VRAM sits
                lt_rgnbio  nbio 4.3, the window into VRAM
                lt_rgih    ih 6.0, the interrupt ring
                lt_rgmes   mes 11, the scheduler firmware's queue
                lt_rgq     the hardware queues
                lt_rgcp    the PM4 command processor
    src/dev/pci   Palare at level 4
                lt_pcfg    config space
                lt_pcap    the capability list
                lt_pbar    the six BARs
                lt_pmsix   the MSI-X table
                lt_prom    the expansion ROM
                lt_pflr    function level reset
                lt_tt*     the same again for Tenstorrent, plus
                           lt_ttwin for the configurable windows

    src/as/amd  lt_gasm    a line of AMDGCN text into words
                lt_gapr    a decoded instruction back into text
                lt_gaop    what a field's value is called
                lt_gabt    the raw bit escape for probe rigs
    src/as/sass lt_sasm    a line of SASS text into 128 bits
                lt_sapr    a decoded instruction back into text

    src/why     lt_why     why a translation stopped
                lt_abd     the abend dump
    src/obs     lt_obs     what Latimer saw while it ran
    src/dbg     lt_dbg     stopping a kernel partway through
    src/mm      lt_mmb     a litmus test as one block per thread
                lt_mmk     a litmus test as one kernel
                lt_mmd     one model's answer against another's
    src/core    lt_cfg     the environment, read once
                lt_prm     one parameter block, filled the same way

## Commands, by what you are trying to do

**Run something.**

    make && sudo make install             latimer onto your PATH
    latimer run kernel.cubin              one kernel on the best host here
    latimer run --host cpu kernel.hsaco   force a host, or LT_HOST=cpu|nv|amd
    latimer doctor                        what this machine can use
    make ltdemo
    latimer ./ltdemo tests/kernels/tri_vadd.cubin   a whole program, no card needed
    make check                            detect the machine, one kernel per host
    make quick                            the README's commands, actually run

**Check a change.**

    make test       every test in its own process, CRASH and HUNG cost one test
    make assay      every encoding table against its assembler, about two
                    minutes, so put the kettle on
    make rules      the rules, as far as a script can check
    make layers     who may name whom
    make cites      every hardware fact names its source
    make regen      generated spec files match their generators
    make optchk     each optimisation against the baseline

`make` does not rebuild the runners. Run `make ltrt ltx ltblas` before
quoting any number from them, because a stale runner has given wrong figures
more than once.

**Decide what to do next.**

    make fatx scan
    ./fatx obj/ggml89                     LT_GGML names the ggml-cuda.dll
    ls obj/ggml89/*.cubin > obj/g89.lst
    ./scan -f obj/g89.lst                 rank refusals by kernels
    ./scan -d out.dump kernel.cubin       an abend dump of the first refusal

Rank by kernels, not instruction count. A kernel is only useful whole.

**Look inside a kernel.**

    ./sdump -n kernel.cubin     name every kernel in a cubin
    ./sdump -o kernel.cubin     one line an instruction, opcode first
    ./sdump -d a.cubin b.cubin  which bits moved between two compiles
    ./ltas -p kernel.cubin      every SASS instruction as source
    ./ltrace k.ptx name all     every event while it ran
    ./ltdbg k.ptx name          one operation at a time, -g PORT for gdb
    ./xstat kernel.cubin        bytes and frame traffic per block

**Needs a card or another toolchain.**

    make ltrt       emit SASS for a cubin, run both on the NVIDIA card, diff
    make nvdump     run one cubin on the card and keep what it wrote
    make xdump      the same on x86, for make agree to compare
    make amdrt      a translated cubin on an AMD card, needs ROCm
    make nvx        put pythia/spec/probe.spec to the installed driver
    make mkcub      PTX to cubin through the installed driver
    make zrun       a cubin as HLASM under z390

`make help` has the full list and the environment variables.

## Adding an instruction

1. Scan first, so the instruction is chosen by what it unblocks.
2. If the encoding or a field's meaning isn't already sourced, source it.
   AMD comes from llvm-mc and the ISA PDFs. NVIDIA comes from Mesa's NAK or
   from a question in `pythia/spec/probe.spec` put to the installed driver.
3. Add the row to the spec, and the lowering to `lower.spec`. If Lingua has
   no word for what it does, add the word to `spec/ir/ops.spec` rather than
   working around it.
4. `make gen`, then a test in a family listed in `fam_order` in
   `tests/tmain.c`. A test in an unlisted family would never run, so the
   runner refuses to start.
5. `make test assay`, then scan again and compare.

## Things that cost an afternoon

- `nvcuda.dll` in the repo root is Latimer's shim. Anything loading the real
  driver must name its full system path.
- A faulting kernel poisons the CUDA context, so run one cubin per process.
- The corpora under `obj/` are not in a clean clone. `make corpus`,
  `make gcorpus` and `fatx` rebuild them.
- `make gcover` overwrites `obj/gcx.lst`, so build the list after it.
- No NVCC, `nvdisasm` or `cuobjdump`, ever. Not even a little bit, not even to
  check.

# Tools

G'day, Kia ora and Hello!

I will work on this later. Yes I am messy.

Each one is built by the make target of the same name. `make help` has the
whole list.

## The front door

| | |
|---|---|
| `latimer` | run a program against Latimer's shim instead of the vendor's, and reach the rest by a word (`latimer doctor`, `latimer run`) |
| `ltrun` | one kernel, one command, one answer, on whatever host is here |
| `ltdemo` | a CUDA driver API program that owns none of Latimer |

## Looking inside a kernel

| | |
|---|---|
| `ltrace` | run a kernel and print what Latimer saw |
| `ltdbg` | walk a kernel one operation at a time |
| `ltas` | the SASS assembler on the command line |
| `scan` | lower a pile of kernels and tally what got refused, whatever the guest |
| `xstat` | what the x86 emitter produced, counted |
| `ltapi` | which runtime entry points a program asks for, and whether Latimer has one |

## Checking Latimer against itself, or against a card

| | |
|---|---|
| `ltrt` | a cubin, lowered and emitted back out, against the original |
| `ltx` | the store is an optimisation, so prove it changes nothing |
| `ltmm` | run the litmus tests and hold what happened against what the model allows |
| `ltblas` | the numerical harness for the substituted BLAS |
| `ltz` | a cubin in, HLASM out |
| `xdump` | run a cubin's translation on the CPU and keep what it wrote |
| `agree` | hold what the NVIDIA card wrote against what the AMD card wrote for the same kernel |
| `hwrun` | put a cubin on the card, optionally patched, and read the answer |
| `mlrun` | the same across many lanes, each lane's answer read back on its own |
| `amdrt` | put Latimer's own gfx942 output on a real card and see what it does, needs ROCm |
| `rocr` | ROCm's own hsa-runtime64 against Palare, one step at a time |

## Programs the tests run

| | |
|---|---|
| `ltcrt` | a CUDA runtime API program that owns none of Latimer |
| `ltvmm` | a CUDA driver API program that asks for its memory through the virtual memory allocator |

## Asking the installed system

| | |
|---|---|
| `crtprb` | put questions to the installed CUDA runtime |
| `fatprb` | decompress every fatbin on this disk and see what the front ends make of it |
| `fatx` | write out the image Latimer would choose from every fatbin in a DLL |
| `hdet` | detecting the hosts, shared by `latimer` and `ltrun` |

## Building things

| | |
|---|---|
| `gcorpus.sh` | build the AMDGCN kernels `spec/gcn/corpus.spec` asks for |
| `pcorpus.sh` | build the PTX corpus `spec/ptx/corpus.spec` asks for |
| `tcorpus.sh` | build the Tensix corpus `spec/ttx/corpus.spec` asks for |
| `mkent.py` | write `include/lt_ent.h` and the four `.def` files, or check them |
| `package.sh` | build what a release ships and leave one archive |

## The loose PTX files

`bchk`, `fchk`, `lchk`, `mchk`, `mdiv`, `mtchk`, `pchk` and `vchk` are the
kernels behind probe findings, cited by `spec/sass/sm70p.spec` and
[FINDINGS.md](../docs/FINDINGS.md). Nothing uses `hw.ptx` at the moment.

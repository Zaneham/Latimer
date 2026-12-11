# Status

Please do note with Ollama. For now those runs use ggml's kernels compiled by [Booth](https://github.com/Zaneham/Booth) which is currently the suggested compiler of choice, with Ollama itself unchanged. A downloaded Ollama finds the fake Latimer card and loads a model onto it and as of writing stops at `cudaFuncGetAttributes`, which the shim doesn't answer yet. That one is next.

Where it builds:

| Platform | State |
|---|---|
| Windows x86-64, gcc (MinGW) | Built and tested |
| Linux x86-64, aarch64 and RV64, gcc | Built and tested on cfarm |
| Linux x86-64, clang 18 | Built and tested |
| Linux x86-64 and aarch64, gcc 13 | Built and tested on every push, in CI |
| Windows x86-64, gcc 16 (MSYS2) | Built and tested on every push, in CI |
| musl, the BSDs | Should compile, untested |
| macOS, MSVC | Not supported |

Hosts, where a kernel can end up. Ops is how many of Lingua's 183 operations the host emits, from `tests/mtx.want`.

| Host | Ops | Tests | Has run on |
|---|---|---|---|
| x86-64 | 175 | 74 | A Ryzen 5 7600X. Qwen answered on it |
| aarch64 | 175 | 41 | cfarm |
| RV64 | 175 | 44 | cfarm |
| z/Architecture | not in the matrix | 63 | z390, and briefly a real mainframe |
| SPIR-V through Vulkan | 163 | 35 | An RTX 4060 Ti and a Radeon (gfx1036) |
| NVIDIA SASS, sm_89 | 162 | 50 | An RTX 4060 Ti |
| AMD, gfx942 and gfx1100 | 163 | 32 | An MI300X (gfx942) |
| Tensix SFPU | not in the matrix | 30 | A Blackhole. Wormhole is checked against what Tenstorrent publishes |

Guests, what it can read:

| Guest | Tests | Against a real corpus |
|---|---|---|
| SASS | 184 | Ollama's ggml at sm_89, where 3669 of 6714 kernels refuse nothing and 97.6% of instructions lower |
| PTX | 93 | Booth's output lowers, including all twelve BLAS kernels. ggml's own PTX mostly stops on nested scopes and `vprintf` |
| AMDGCN, gfx900 to gfx1200 | 109 | 1866 of 2138 kernels over eight targets refuse nothing |
| Tensix, Wormhole B0 and Blackhole | 53 | Checked against tt-llk |

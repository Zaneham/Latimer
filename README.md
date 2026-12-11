<div align="center">
  <img src="assets/latimer-logo.png" alt="Latimer" width="720">
  <h1>LATIMER</h1>
</div>

Latimer is a dynamic binary translator that allows a user to run already compiled programs on multiple different GPUs as well as CPUs. 

## What it does

Latimer does two super duper important things.

I built this because there isn't much good dev tooling for GPUs. What's out there tends to be made for one company or for one job, and very little of it is easy to use.

The first is translation. Hand it a kernel compiled for one GPU, whether that's a cubin, an hsaco, PTX or a Tensix kernel, and it translates it for whatever is actually in the machine. That can be a CPU or another vendor's card. It can also stand in front of a whole program that expects a card and answer its CUDA, HSA and cuBLAS calls, so the program runs unmodified. That's how Ollama with Qwen, built for my NVIDIA GPU, has answered on an MI300X (one of AMD's data centre GPUs) and on a plain CPU.

The second is emulation. Translation gets you the right answer, but it can't show you how the GPU itself behaves, so a kernel with a missing wait or a wrong scoreboard runs perfectly happily. The emulator runs the kernel under its own machine's rules, one instruction at a time. It catches AMDGCN wait counters, SASS scoreboards, the Tensix vector unit's two-cycle results and PTX races across a barrier, all of which would go wrong on the real card. It has already caught one in Latimer's own SFPU back end.

## Getting started

There are prebuilt binaries on the [releases page](https://github.com/Zaneham/Latimer/releases) if you'd rather not build it and just want to work with the thing. Unpack one, put its folder on your PATH, and run the same commands from inside it, without the `make` lines.

You need a C compiler (most will do please check below), NASM and make. You don't need a GPU, and you only need OCaml if you change something under `spec/`, because the generated tables are checked in.

    make
    sudo make install
    latimer run --host cpu tests/kernels/tri_vadd.hsaco
    latimer run --host cpu tests/kernels/tri_vadd.cubin
    latimer run --host cpu tests/kernels/tri_vadd.ptx

On Windows, drop the `sudo` and put the folder `make install` names on your PATH.

That's one kernel compiled three ways for two vendors. Each run translates it for the machine you're on, runs it, and prints a digest at the end, and all three digests match.

To see what Latimer can use on your machine, run the doctor:

    latimer doctor

To run a whole program that expects a card:

    make ltdemo
    latimer ./ltdemo tests/kernels/tri_vadd.cubin

`ltdemo` is a small CUDA program that adds two vectors. `latimer` starts it with Latimer's shim in place of the vendor's library, so the kernel gets translated and run here, and afterwards it tells you which library the program really loaded and anything it refused. Swap `./ltdemo` for your own program and its arguments.

If you have a card, `make check` works out what's in the machine and runs a kernel on each host it finds. `make run RUN=<kernel>` runs one kernel on the best host, and `LT_HOST=cpu`, `nv` or `amd` picks one yourself.

## Features

- Runs kernels compiled for one vendor on another vendor's card, or on a CPU with no card at all. Ollama with qwen2.5, built for NVIDIA, has run on an AMD machine.
- Four guests: AMDGCN, PTX, SASS and Tenstorrent Tensix.
- Eight hosts: x86-64, aarch64, RV64, z/Architecture, SPIR-V through Vulkan, AMD cards, NVIDIA cards and the Tensix SFPU.
- Every hardware fact says where it was read. Opcodes are never typed from memory, and every encoding table is checked against a real assembler.
- A memory model checked with litmus tests across x86, aarch64, RISC-V, z/Architecture (don't ask, or do!), AMDGCN and PTX.
- No CUDA toolkit anywhere. PTX is a published grammar, and what's known about SASS comes from [Mesa NAK](https://gitlab.freedesktop.org/mesa/mesa/-/tree/main/src/nouveau/compiler), [SASS King](https://github.com/florianmattana/sass-king) and from asking the card.

## Documentation

- [Using it](docs/usage.md)
- [Status](docs/status.md), where it builds and what each host and guest has run on
- [Subsystems](docs/subsystems.md)
- [Working on Latimer itself](docs/working-on-latimer.md)
- [PALARE.md](docs/PALARE.md), the virtual device and how deep it goes
- [agents.md](docs/agents.md), a tour of the codebase
- [FINDINGS.md](docs/FINDINGS.md), everything probing the hardware turned up
- [BENCHMARK.md](docs/BENCHMARK.md), how long translation and running take
- [pythia/readme.md](pythia/readme.md), the probes
- [blas/README.md](blas/README.md), the cuBLAS calls Latimer answers itself
- [spec/SOURCES.md](spec/SOURCES.md), every document the specs cite
- [src/as/amd](src/as/amd/README.md) and [src/as/sass](src/as/sass/README.md), the assemblers

## Etymology

A latimer was a medieval interpreter, from *latiner*, someone who knew Latin and could speak to foreigners on your behalf. Which I think fits rather well for a binary translator of all things.

The logo itself contains poems in two old languages. Isidore of Seville asked *ubi sunt reges?* Where are the kings? Centuries later an unknown Anglo-Saxon poet, writing about a man who had buried his lord and outlived everyone he loved, asked that same question again: *hwær cwom mearg? hwær cwom mago?* Where is the horse? Where is the young man? When you're trying to convey emotions as profound as grief you can't just copy Isidore or someone else. Kings and emperors meant little to him, so he grieved in horses and friends and empty benches, and it still reaches us a thousand years on.

## Acknowledgements 

- The people behind [Mesa's NAK](https://gitlab.freedesktop.org/mesa/mesa/-/tree/main/src/nouveau/compiler). Most of what Latimer knows about SASS comes from NAK, and they also pointed me at sources I'd never have found on my own.
- Florian Mattana's [SASS King](https://github.com/florianmattana/sass-king), and the write-ups behind it ([part one](https://florianmattana.com/posts/sass_king/), [part two](https://florianmattana.com/posts/sass-king-part-2-reading-the-compiler-mind/)).
- Various wonderful people who have emailed in about my GPU compiler [Booth](https://github.com/Zaneham/Booth)
- [Hot Aisle](https://hotaisle.xyz/) who has been helping with Booth and this project by extension by providing access to the MI300X I have been testing on
- Tenstorrent who provided a Blackhole accelerator 
- My friends, family and wonderful colleagues who cared about me enough to listen to me rambling on about sweeping opcode lists.


## On Reverse Engineering

None of NVIDIA's tooling has been used during this project (nvcc, nvdisasm, cuobjdump). It all had to be painfully done myself unfortunately and several of the tools I made and used exist within this repository (please mind the names, my flatmate introduced white rum to me that day)

NVIDIA doesn't document SASS (unfortunately), so there was no manual to read and nothing to disassemble with. Instead I asked my own card. Latimer's own subsystem Pythia writes a small kernel, sets one bit of an instruction at a time, runs it, and watches what changes. The NVIDIA Extractor 3000 maps what each bit of an instruction word does, and the Sifter 4000 sweeps the whole opcode space looking for instructions nobody names. Everything Latimer knows about SASS comes from that, from Mesa's NAK and SASS King, and from PTX, which NVIDIA does publish. Each fact says where it came from, and you can trace it back in [FINDINGS.md](docs/FINDINGS.md) and [spec/SOURCES.md](../spec/SOURCES.md).

What Latimer never does is take apart NVIDIA's own software to read the answers out of it. Running somebody's compiled program through a translator is a different thing, and that's the whole point of Latimer, the same as QEMU or Rosetta. Give it a cubin and it'll translate it, whoever compiled it.

Throughout my project if I had to use a compiler to test I used my own which is called Booth.

## License

Apache 2.0, see [LICENSE](LICENSE).

## Contact

Feel free to contact me on the email attached to my GitHub, LinkedIn or you're more than welcome to visit my [website](https://zanehambly.com). 

# Pythia

G'day, Kia ora and Hello!

Welcome to Pythia!

This is named after the historical name of the oracle of Delphi itself. I, personally, don't like how everyone calls "an external reference to compare your code against" an "oracle" as if it's a source of truth. This is because if you know anything about the real Oracle, she fully gave vague and unclear advice and although she helped you had to figure out a whole lot yourself. Which is rather fitting for the subsystem that contains all my probes and such eclectic features as the Nvidia mega guzzler 3000 (I was introduced to Limoncello when I made this).

## How to use

Everything in here talks to an NVIDIA card through the driver that's already installed, so you need the card and the driver and nothing else. You don't need the CUDA toolkit, and you're not allowed it either. nvgard won't let any of these start while `nvcc`, `nvdisasm`, `cuobjdump` or `ptxas` is on your PATH.

    make nvx       the Extractor 3000 over pythia/spec/probe.spec
    make nvo       the Annihilator 5000 over pythia/spec/oprobe.spec, needs Booth (BOOTH=) and OCaml
    make nvsift    the Sifter 4000, with SIFT= for its arguments
    make corpus    the Extractor 3000 over spec/sass/corpus.spec
    make sprobe    builds sprobe, which runs one hand written SASS file on the card

A short sift, the first thirty-two opcodes:

    make nvsift SIFT="--from 000 --to 01F"

What comes back goes under `obj/`, and anything worth keeping ends up in [FINDINGS.md](../docs/FINDINGS.md) with where it was read.

The sweeps are hard on the machine. Every instruction the card rejects costs a few driver errors, and a long sift can freeze your screen and audio for a second or two at random. Don't run one while you're doing anything you care about.

## Features

The generators are OCaml, in `gen/`, and the tools they drive are C, in `tools/`.

- **The NVIDIA Extractor 3000** (`gen/nvx3000.ml`), the first part of the Nvidia mega guzzler 3000. It writes one PTX kernel per probe, has the driver's own JIT compile it through `mkcub`, and reads back what came out with `sdump`. Where a probe has a hole in it, it sets one bit at a time and tells you which bits of the instruction word moved.
- **The NVIDIA Annihilator 5000** (`gen/nvo5000.ml`), the Extractor 3000 with a type checker in front of it. The probes are OCaml, ocamlc checks each one against Booth's Kernel module, and Booth turns it into PTX. PTX has no type checker, and this does.
- **The NVIDIA Sifter 4000** (`gen/nvs4000.ml`), or the mega nvidia guzzler extraordinaire, depending on the day. It sweeps all 4096 values of the opcode field looking for instructions nobody names, launches each one against a baseline with a nop in that slot, and reports which registers and which bytes of memory moved. It builds each body three different ways (`--body scav`, `ocaml` or `lat`, the last with no compiler involved at all), and `--xcheck` runs all three and tells you where they disagree.
- **nvgard** (`gen/nvgard.ml`), the guard that keeps the toolkit out.
- **The tools.** `mkcub` turns PTX into a cubin through the driver, `sdump` says what a cubin actually contains, `nvload` loads one without running it, `nvfire` runs one candidate in a process that expects to be killed, `nvpack` puts a kernel in a cubin of Latimer's own, `nvdump` runs a cubin and keeps what it wrote, and `vmprobe` finds out what the driver's memory allocator calls things.
- **Hand written probes** in `asm/`. The `.sass` files go through `sprobe`, and the `.amd` ones are gfx1100 kernels that `make assay` checks against GNU as.

## What it's found

The whole list is in [FINDINGS.md](../docs/FINDINGS.md), but these are the good ones.

- The CUDA loader doesn't check opcodes at all, the SM does. All 4096 opcodes load fine on sm_89, and only running them tells you anything.
- Forty-two opcodes execute and nothing anywhere names them.
- Fourteen encodings recovered straight from the card, including `sad`, `vabsd4`, `i2i`, `brx` and the generic `ld`, `st` and `atom`.
- A sweep of 625 PTX probes turned up twenty opcodes Mesa's NAK had and Latimer didn't.
- Booth's probes reach encodings the hand written ones never did, because no hand written probe ever does 64-bit index arithmetic.
- Sweeping the opcode space makes the whole machine unstable, which is why the warning above is there.

It's quite lovely actually! I'm currently sending some patches upstream to NAK (I just have to learn Rust, lord help me).
# Palare

Mahalo!

The rest of Latimer translates a kernel and runs it somewhere else, answering
the vendor's API so the program never gets near a driver. Palare goes the
other way. It pretends to be hardware, so the vendor's own runtime and kernel
driver run on top of it without being changed.

A device that passes is taken for something it isn't, and nobody asks again.
The name is the old spelling of Polari, the language that let people pass.

## Why bother

Booth needs a target it owns. Its CI checks AMD codegen against a pinned fork
of tinygrad's mockgpu, and a compiler is only as trustworthy as the emulator
it's checked against.

A device model is also a way of finding things out. Running the real amdgpu
driver against my own registers shows what the driver assumes and nobody
wrote down.

And it finishes the set. The translator is qemu-user for kernels, the shim is
WINE for the runtime, and Palare is the other half.

## How deep it goes

The deeper it goes, the less of the stack I have to reimplement and the more
of the real one runs. That only works where the interfaces are written down
somewhere I'm allowed to read.

```
                      AMD            Tenstorrent    NVIDIA
level 1  API          exists         partial        exists
level 2  ioctl        KFD + drm      the NoC        not yet
level 3  MMIO / CP    amdgpu regs    documented     not yet
level 4  PCIe device  yes            yes            not yet
```

NVIDIA stops at level 1 for now. NVIDIA doesn't write the deeper stuff down,
and the licence says I can't take their software apart to find out. Nothing
says I can't read what other people already worked out though, and the Nouveau
folks have spent years poking that particular bear so I don't have to. So it
isn't never, it's when I've finished reading.

- **Level 1, the API.** `hsa_*` and `cu*` answered directly. That's the shim
  on the main path.
- **Level 2, the ioctl.** The KFD calls, the sysfs topology and a DRM render
  node, so ROCm's real `hsa-runtime64` sits on top. On Linux it's an
  `LD_PRELOAD` over `open`, `ioctl`, `mmap` and `close`, and a store to the
  doorbell page is caught with `userfaultfd` and turned into a ring.
- **Level 3, MMIO and the command processor.** Registers by IP block,
  doorbells, rings, AQL dispatch, GPUVM page tables and the interrupt ring, so
  the real amdgpu driver runs against it.
- **Level 4, a PCIe device.** Config space, BARs, MSI-X and the expansion ROM.
  A BAR access goes to the same register file level 3 already has.

When a dispatch comes in, Palare reads the AQL packet, takes the grid, the
workgroup and the kernarg pointer, finds the translation `xlat` already has
for that code object, runs it on whichever host is executing, and writes the
completion signal back. It never grows an interpreter of its own.

## Trying it

Linux only, and the second and third need ROCm.

    make passing    build libpassing.so
    make rocr       build a small HSA program against the real ROCm runtime
    make rocrun     run that program on Palare as a gfx942, with a trace

It ends on sixteen sums, all of them right. A gfx1100 doesn't get that far yet,
because its aperture calls refuse. See Not decided yet, below.

## Where it lives

```
src/dev/ioc   the ioctl surface                   names src/dev/core, nothing else
src/dev/reg   registers, doorbells, the CP        names src/dev/core, nothing else
src/dev/pci   config space, BARs, interrupts      names src/dev/core, nothing else
src/dev/core  what the device is                  names nothing in src/dev
```

`src/dev/core` is what the device actually is, so identity, memory, queues, events
and the translation on the AMD side, and the NoC on the Tenstorrent one. The
levels above it are just ways of getting at that state, and an ioctl and a
register write that mean the same thing meet there or not at all. Nothing
outside `src/dev` may name it, so it can be lifted out without the rest
noticing.

It was called Passing first, so the library is still `libpassing.so` and the
device still calls itself `passing-gfx1100`.

## When it can't

Kernels are translated whole at load, so most refusals happen when a code
object loads, long before a doorbell rings. That's an ordinary error the
runtime already knows how to deal with.

For the rest it works like a z/OS batch step. A dispatch that can't finish
takes down its queue and not the device. It gives its refusal code from
`spec/why/codes.spec`, `src/obs` records it, `src/why` writes the abend dump,
and the device stays up. A hang is the one thing worse than a wrong answer.

## Tenstorrent

Level 4 presents a Wormhole B0 or a Blackhole A0, with config space, three
64-bit BARs, the configurable windows behind BAR 0 and BAR 4, and the link
reset. There's no expansion ROM, no resizable BAR and no FLR, each for a
sourced reason, and no interrupt capability, because nothing on disk says
which one the part has.

Level 2 is the NoC, since Tenstorrent has no command processor or ring. A
window in BAR 0 resolves to a tile and an address, and `src/dev/core/lt_noc*.c`
answers with coordinates on both NoCs, dimension-order routing on the torus,
broadcast rectangles, and reads and writes held to each part's length and
alignment rules. The NIU registers and the atomics are documented but not
modelled yet, so they refuse and name the tile and address.

None of the Tenstorrent side has been run against a card yet.

## Where the facts come from

Every interface comes from something I'm allowed to read, so the Linux kernel
tree, ROCT, the HSA specification, tt-metal and the Tenstorrent ISA docs.
Nothing comes from taking apart a vendor's tools. Where a fact can't be
sourced, the model refuses and says which fact and which document it wanted.

## Not decided yet

- Whether the executing host is picked at build time or run time.
- Whether level 3 does one ASIC properly or several loosely.
- Which HSA error a refused dispatch should raise. Below KFD minor 13 the
  runtime has no handler on an internal queue, so there it raises none (see
  FINDINGS.md), but above that it's still open.
- Where the gfx1100 aperture constants come from. They can be derived but not
  quoted, so the aperture ioctls refuse for now.
- Where the memory behind DMA comes from at level 4.
- Whether address translation (XNACK, SVM, ATS and PRI) is ever in scope.

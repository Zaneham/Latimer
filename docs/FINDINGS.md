# Findings

These are things I learned about hardware and vendor software while building
Latimer that I couldn't find written down anywhere else. Each one says what's
true, how I found it, and what's still open.

Please don't hate me, yes I know there is quite a bit here. This is a year of staring at dumps going "huh" and some assistance from LLMs. Writing is a mix of me and Qwen and later Claude Sonnet (and some Opus) expanding on voice to text notes / stuff on the scratchpad.

The Dev branch I use is kept private so any mention of certain commit hashes are for me to go back to. Had far too many ideas and edits, revisions and ramblings which would just be an absolute mess. Plus I may eventually want a job in the industry you know!

## Contents



-[The NVIDIA card](#the-nvidia-card)
  - [The CUDA loader doesn't check opcodes, the SM does](#the-cuda-loader-doesnt-check-opcodes-the-sm-does)
  - [Forty-two opcodes execute and nothing names them](#forty-two-opcodes-execute-and-nothing-names-them)
  - [Sweeping the opcode space makes the machine unstable](#sweeping-the-opcode-space-makes-the-machine-unstable)
  - [Eleven of the forty-two, by which sources they read](#eleven-of-the-forty-two-by-which-sources-they-read)
  - [Eight SASS opcodes NAK doesn't name](#eight-sass-opcodes-nak-doesnt-name)
  - [NAK's coverage is easy to undercount](#naks-coverage-is-easy-to-undercount)
  - [Twenty opcodes Mesa had and Latimer didn't](#twenty-opcodes-mesa-had-and-latimer-didnt)
  - [Fourteen encodings recovered from the card](#fourteen-encodings-recovered-from-the-card)
  - [What the driver emits that's still unnamed](#what-the-driver-emits-thats-still-unnamed)
  - [cp.async is three instructions and the card names all three](#cpasync-is-three-instructions-and-the-card-names-all-three)
  - [SASS has no divide, and what rcp64h and rsq64h are for](#sass-has-no-divide-and-what-rcp64h-and-rsq64h-are-for)
  - [What running the NVIDIA host on the card showed](#what-running-the-nvidia-host-on-the-card-showed)
  - [Four ways hand written SASS goes wrong quietly](#four-ways-hand-written-sass-goes-wrong-quietly)
  - [FMNMX has no stated NaN mode, so the numeric minimum is built from integers](#fmnmx-has-no-stated-nan-mode-so-the-numeric-minimum-is-built-from-integers)
  - [Bit 80 of BAR promises that the whole CTA arrives](#bit-80-of-bar-promises-that-the-whole-cta-arrives)
  - [Bit 76 on ldg and stg does nothing I can see](#bit-76-on-ldg-and-stg-does-nothing-i-can-see)
  - [ty 6 is a 128-bit access](#ty-6-is-a-128-bit-access)
  - [imad, imad64 and lea have a carry in](#imad-imad64-and-lea-have-a-carry-in)
  - [The shared address stride shifts the register and not the offset](#the-shared-address-stride-shifts-the-register-and-not-the-offset)
  - [hadd2 with bit 78 set is a convert](#hadd2-with-bit-78-set-is-a-convert)
  - [ssz and dsz are widths on every conversion](#ssz-and-dsz-are-widths-on-every-conversion)
  - [hmma's source type field picks bf16](#hmmas-source-type-field-picks-bf16)
  - [us2r reads a block's index into a uniform register](#us2r-reads-a-blocks-index-into-a-uniform-register)
  - [An indirect call in ggml is a device printf](#an-indirect-call-in-ggml-is-a-device-printf)
  - [A cubin says which SM it's for in e_flags](#a-cubin-says-which-sm-its-for-in-e_flags)
  - [A cubin has to carry its shared memory size](#a-cubin-has-to-carry-its-shared-memory-size)
  - [Where the dynamic shared window begins](#where-the-dynamic-shared-window-begins)
  - [The sifter's three harnesses seed with different instructions](#the-sifters-three-harnesses-seed-with-different-instructions)
- [NVIDIA memory ordering](#nvidia-memory-ordering)
  - [membar at gpu scope doesn't make another SM's write visible](#membar-at-gpu-scope-doesnt-make-another-sms-write-visible)
  - [0x9ab isn't what makes another SM's stores visible](#0x9ab-isnt-what-makes-another-sms-stores-visible)
  - [What the driver does with PTX's cache operators and scopes](#what-the-driver-does-with-ptxs-cache-operators-and-scopes)
  - [Every SASS access was reaching the IR as weak](#every-sass-access-was-reaching-the-ir-as-weak)
  - [Store buffering only interleaves with fences in it](#store-buffering-only-interleaves-with-fences-in-it)
  - [The wave64 exchange needs a membar before its barrier](#the-wave64-exchange-needs-a-membar-before-its-barrier)
  - [BAR.SYNC orders memory at CTA scope on its own](#barsync-orders-memory-at-cta-scope-on-its-own)
- [PTX and the driver's JIT](#ptx-and-the-drivers-jit)
  - [ptxas turns two very different compilers into the same words](#ptxas-turns-two-very-different-compilers-into-the-same-words)
  - [Booth reaches encodings the hand written probes never did](#booth-reaches-encodings-the-hand-written-probes-never-did)
  - [The PTX ISA specification was on this disk the whole time](#the-ptx-isa-specification-was-on-this-disk-the-whole-time)
  - [A nested scope in PTX is a call](#a-nested-scope-in-ptx-is-a-call)
- [AMD's ISA, gfx9 to gfx12](#amds-isa-gfx9-to-gfx12)
  - [A FLAT offset is unsigned and a GLOBAL one is signed](#a-flat-offset-is-unsigned-and-a-global-one-is-signed)
  - [The DS offsets mean two different things](#the-ds-offsets-mean-two-different-things)
  - [ds_bpermute returns zero from a lane that's off](#ds_bpermute-returns-zero-from-a-lane-thats-off)
  - [A wide scalar load can overwrite its own address on gfx1200](#a-wide-scalar-load-can-overwrite-its-own-address-on-gfx1200)
  - [RDNA4 puts the workgroup id in TTMP](#rdna4-puts-the-workgroup-id-in-ttmp)
  - [gfx1200's split barrier collapses onto the wait](#gfx1200s-split-barrier-collapses-onto-the-wait)
  - [s_sendmsg message 3 means two things](#s_sendmsg-message-3-means-two-things)
  - [An xor into EXEC is the else half](#an-xor-into-exec-is-the-else-half)
  - [RDNA3.5 has a scalar float ALU](#rdna35-has-a-scalar-float-alu)
  - [What gfx942 and gfx1100 can't do in f64 and bf16](#what-gfx942-and-gfx1100-cant-do-in-f64-and-bf16)
  - [What's left in the RDNA corpus](#whats-left-in-the-rdna-corpus)
  - [An MFMA that comes in goes back out as one](#an-mfma-that-comes-in-goes-back-out-as-one)
  - [gfx1100's WMMA layout](#gfx1100s-wmma-layout)
- [ROCm, the KFD and amdgpu](#rocm-the-kfd-and-amdgpu)
  - [ROCm maps its memory on the render node](#rocm-maps-its-memory-on-the-render-node)
  - [The KFD dispatches on the ioctl number alone](#the-kfd-dispatches-on-the-ioctl-number-alone)
  - [RUNTIME_ENABLE never gated a queue](#runtime_enable-never-gated-a-queue)
  - [What hsa_init needs from the topology tree](#what-hsa_init-needs-from-the-topology-tree)
  - [HIP divides by the wave front size before ggml sees a device](#hip-divides-by-the-wave-front-size-before-ggml-sees-a-device)
  - [ROCm 5.7.1 refuses code object v6, and 6.2.4 loads it](#rocm-571-refuses-code-object-v6-and-624-loads-it)
  - [ROCr's loader maps an empty buffer and fills it with its own kernel](#rocrs-loader-maps-an-empty-buffer-and-fills-it-with-its-own-kernel)
  - [The blit shaders sit in one table, each after its own length](#the-blit-shaders-sit-in-one-table-each-after-its-own-length)
  - [ROCm 7 hands the command processor a PM4 buffer first](#rocm-7-hands-the-command-processor-a-pm4-buffer-first)
  - [gfx942 is GC 9.4.3, and an MI300X's topology is enough to run a kernel](#gfx942-is-gc-943-and-an-mi300xs-topology-is-enough-to-run-a-kernel)
  - [A VBIOS with no part number sends amdgpu through a null pointer](#a-vbios-with-no-part-number-sends-amdgpu-through-a-null-pointer)
  - [Bus mastering goes on in the interrupt block, not at probe](#bus-mastering-goes-on-in-the-interrupt-block-not-at-probe)
  - [Nothing on this disk explains the bit amdgpu sets for MSI](#nothing-on-this-disk-explains-the-bit-amdgpu-sets-for-msi)
- [Tenstorrent](#tenstorrent)
  - [Tensix cross-lane instructions gate the write, not the read](#tensix-cross-lane-instructions-gate-the-write-not-the-read)
  - [Most of tt-llk's SFPLOADMACRO is one arm of an either/or](#most-of-tt-llks-sfploadmacro-is-one-arm-of-an-eitheror)
  - [SFPCAST mod 2 is a documented bug that's useful](#sfpcast-mod-2-is-a-documented-bug-thats-useful)
  - [The SFPU can't take a kernel argument, and that isn't what stops it](#the-sfpu-cant-take-a-kernel-argument-and-that-isnt-what-stops-it)
  - [Tenstorrent's rnd_mode field is two bits](#tenstorrents-rnd_mode-field-is-two-bits)
  - [A Tenstorrent BAR is a rack of windows software aims](#a-tenstorrent-bar-is-a-rack-of-windows-software-aims)
  - [Tenstorrent's PCIe identity is readable and its interrupt isn't](#tenstorrents-pcie-identity-is-readable-and-its-interrupt-isnt)
  - [The NoC layout is in the diagram source, and it runs](#the-noc-layout-is-in-the-diagram-source-and-it-runs)
  - [Blackhole's Ethernet L1 is 512 KiB in the documents and 256 in tt-umd](#blackholes-ethernet-l1-is-512-kib-in-the-documents-and-256-in-tt-umd)
- [ggml, llama.cpp and Ollama](#ggml-llamacpp-and-ollama)
  - [Every CUDA runtime program reaches the driver through cuGetProcAddress](#every-cuda-runtime-program-reaches-the-driver-through-cugetprocaddress)
  - [ggml touches 57 of cudart's 460 entry points and needs every one](#ggml-touches-57-of-cudarts-460-entry-points-and-needs-every-one)
  - [The fatbin container](#the-fatbin-container)
  - [Two places RFC 8878 isn't enough to write a zstd decoder](#two-places-rfc-8878-isnt-enough-to-write-a-zstd-decoder)
  - [What loading all of ggml costs](#what-loading-all-of-ggml-costs)
  - [llama.cpp sees the runtime and the driver as one device](#llamacpp-sees-the-runtime-and-the-driver-as-one-device)
  - [A ggml kernel runs on the card and on x86 and they agree bit for bit](#a-ggml-kernel-runs-on-the-card-and-on-x86-and-they-agree-bit-for-bit)
- [Running one vendor's kernel on another's card](#running-one-vendors-kernel-on-anothers-card)
  - [A CDNA kernel runs on an Ada card](#a-cdna-kernel-runs-on-an-ada-card)
  - [A wave of sixty-four runs on a warp of thirty-two](#a-wave-of-sixty-four-runs-on-a-warp-of-thirty-two)
  - [ROCm's own copy kernel runs on the NVIDIA card](#rocms-own-copy-kernel-runs-on-the-nvidia-card)
  - [A restore from a saved mask is three cases](#a-restore-from-a-saved-mask-is-three-cases)
  - [A 64-bit value slot written at two widths narrowed a shift](#a-64-bit-value-slot-written-at-two-widths-narrowed-a-shift)
  - [A 128-bit access is two 64-bit ones](#a-128-bit-access-is-two-64-bit-ones)
  - [A tiled sgemm built for CDNA3, RDNA3 and RDNA4 runs on the 4060 Ti](#a-tiled-sgemm-built-for-cdna3-rdna3-and-rdna4-runs-on-the-4060-ti)
  - [The AMD host's allocator puts the sgemm in 62 registers](#the-amd-hosts-allocator-puts-the-sgemm-in-62-registers)
  - [Qwen says Wellington on an MI300X](#qwen-says-wellington-on-an-mi300x)
- [The CPU hosts](#the-cpu-hosts)
  - [The disp8 scale for a broadcast fp16 element is in volume 1](#the-disp8-scale-for-a-broadcast-fp16-element-is-in-volume-1)
  - [94436 x86 encodings agree with llvm-mc](#94436-x86-encodings-agree-with-llvm-mc)
  - [EVEX runs on this desk](#evex-runs-on-this-desk)
  - [RISC-V was converting an unsigned 64-bit integer as signed](#risc-v-was-converting-an-unsigned-64-bit-integer-as-signed)
  - [BCR 14,0 only serialises with fast-BCR-serialization](#bcr-140-only-serialises-with-fast-bcr-serialization)
- [Memory models](#memory-models)
  - [AMD's ISA documents and LLVM disagree about a wave's own stores](#amds-isa-documents-and-llvm-disagree-about-a-waves-own-stores)
  - [The Principles of Operation never says two CPUs agree about one location, yeah take it IBM!](#the-principles-of-operation-never-says-two-cpus-agree-about-one-location)
  - [x86, aarch64 and RISC-V admit nothing their guest forbids](#x86-aarch64-and-risc-v-admit-nothing-their-guest-forbids)
- [Benchmarks and what things cost](#benchmarks-and-what-things-cost)
  - [The CPU noise floor](#the-cpu-noise-floor)
  - [The GPU noise floor](#the-gpu-noise-floor)
  - [Latimer's registers against NVIDIA's compiler](#latimers-registers-against-nvidias-compiler)
  - [What a basic block costs](#what-a-basic-block-costs)
  - [What the fences round a barrier cost](#what-the-fences-round-a-barrier-cost)
  - [Two kernels write a different NaN from the card](#two-kernels-write-a-different-nan-from-the-card)
- [Elsewhere](#elsewhere)
  - [SLATEC's machine constants are commented out, and it fails silently](#slatecs-machine-constants-are-commented-out-and-it-fails-silently)
  - [A private slab loses its stores across a loop on AMD's Windows driver](#a-private-slab-loses-its-stores-across-a-loop-on-amds-windows-driver)
  - [The Radeon's default subgroup isn't its only one](#the-radeons-default-subgroup-isnt-its-only-one)
  - [Vulkan won't say where a cooperative matrix element lives](#vulkan-wont-say-where-a-cooperative-matrix-element-lives)

## The NVIDIA card

Knock knock knockin' on Mr Huang's door.

### The CUDA loader doesn't check opcodes, the SM does

`cuModuleLoadData` on sm_89 will load anything shaped like a cubin. It's a
bouncer who checks you're wearing shoes and lets you in regardless of what's on
your face. I tried all
4096 values of the 12-bit opcode field (3827 Latimer doesn't name, 269 it does)
and an all-zero instruction word, and every one got through
`cuModuleGetFunction` and `cuFuncLoad` too. The checks are real, since a broken
ELF header or `.nv.info` gets `200 INVALID_IMAGE`, a missing kernel name gets
`500 NOT_FOUND`, and `CUDA_MODULE_LOADING=EAGER` changes nothing.

Running them is a different story. Of the 3717 opcode and form pairs Latimer
doesn't name, 97.6% faulted on the card as illegal instructions. 35 wrote a
register, 45 ran and changed nothing I could see, and two (`0x09e` and `0x0a3`)
hung the SM until the watchdog killed it after 20 seconds.

```
3629  fault_715   illegal instruction, the SM refused it
  45  quiet       executed and changed nothing observable
  35  wrote       executed and changed a register
   4  fault_700   illegal address
   2  hung        never returned, the watchdog killed it
   1  fault_716   misaligned address
   1  fault_719   launch failed
```

`0x185`, `0x18a` and `0x18b` gave an illegal address, so they ran and computed a
bad one, and they sit beside `0x181` and `0x186`, which are `ldg` and `stg`.
`0x1c1` objected to an address's alignment. 54 distinct base opcodes came back
live. Ten are ones Latimer names at forms its ladder didn't record (`p2r`,
`vabsd4`, `prmt`, `imadhi`, `i2i`, `i2ip`, `f2ip`, `fdivchk`, `call`,
`warpsync`), and `0x155` and `0x156` are in NAK. That leaves 42.

Found with the Sifter 4000 (`pythia/gen/nvs4000.ml`), pass 1 and the full sweep,
each candidate run against the same kernel with a `nop` in the slot. Driver
12.6, RTX 4060 Ti, journals in `obj/sift/`, pass 1 in `obj/sift/pass1.jrnl`.

### Forty-two opcodes execute and nothing names them

```
write a 32-bit register  0x00e 0x018 0x035 0x041 0x042 0x153
write a register pair    0x02c 0x03d 0x07a 0x14e 0x1c0
illegal address          0x185 0x18a 0x18b 0x1b3
misaligned address       0x1c1
launch failed            0x157
hung the SM              0x09e 0x0a3
ran, wrote nothing       0x004 0x01d 0x01e 0x01f 0x11a 0x11f 0x144
                         0x14a 0x14c 0x152 0x154 0x15a 0x190 0x191
                         0x193 0x199 0x19d 0x19f 0x1ab 0x1af 0x1d0
                         0x1d4 0x1d5
```

Neither NAK (counted by the encoder's call sites) nor Latimer has any of these.
`0x03d` and `0x07a` are the b1 and fp8 tensor core operations, and running them
gave their destination width where differencing through PTX couldn't, since
ptxas gave every fragment the same register in every kernel I tried.

The 23 quiet rows are the ones I trust least. `mov` with `quad` clear writes
nothing, and bits 75:72 also carry `s2r`'s index and `lop3`'s table, so an
all-zero modifier byte switches off a whole class of instruction, and the sweep
used one operand fill. I only watched R0 to R55, so writes above that, to
uniform registers or to predicates are invisible. A few rows showed writes to
`R3` and `R5`, and two runs over known instructions gave three such rows once
and none the next, so I read those as noise. Yes, it's forty-two. The card
picked it, not me.

Found with the Sifter 4000's full sweep. Driver 12.6, RTX 4060 Ti, `obj/sift/`.

### Sweeping the opcode space makes the machine unstable

Each instruction the SM rejects costs about three `nvlddmkm` errors in the
Windows system log, Error level, split between events 153 and 13. At one
candidate every three seconds that's a driver error a second for hours, the
display pipeline stalls, and audio and the screen freeze for a second or two at
random.

```
09:00     5     idle
10:00    20     idle
12:00    40     idle
13:00    40     idle
14:00  1308     sweep running
15:00  4860     sweep running
16:00  4419     sweep running
19:00  7663     sweep running
20:00     5     sweep finished
```

18636 errors in the day against five to forty an hour, stopping within a minute
of the sweep being killed. Nothing is damaged and the driver recovers, but the
state builds up and I reboot afterwards. On a card that's also driving the
display, expect the instability and don't blame whatever else was running.

The 20:00 line is my favourite number in this whole file.

Found by grouping twelve hours of the system log by hour.

### Eleven of the forty-two, by which sources they read

Each of the eleven that wrote a register ran six times with operands chosen to
separate the sources. Every candidate is the sweep's own 128 bits, form 1 with
slot a at 31:24, slot b at 39:32, slot c at 71:64 and the rest clear. Two
launches, the same except where noted.

```
0x218  destination = c exactly, a and b ignored
0x235  destination = c exactly, a and b ignored
0x20e  destination = c with the low byte forced to 0xCC, a and b ignored
0x242  destination = c with the low nibble replaced, by 0xE or 0x4 depending
       on a and not on b or c
0x241  destination is two 16-bit halves selected out of a and b by the low
       nibble of c
0x353  independent of all three, constant across the whole kernel within a
       launch and different between launches
0x34e  a pair. The high half is 0x0000000B throughout, the low half rises
       0x00C58E60, 0x00C59200, 0x00C595A0, 0x00C59940, 0x00C59CE0, 0x00C5A080
       through the kernel, and both halves are identical between launches
0x3c0  writes the high half of the pair only, always 0x0000000B, the same
       value 0x34E puts there
0x23d  writes both halves; the low half tracks c, the high half differs
       between launches
0x27a  the same, and the low half is not c alone
0x62c  nothing, which is expected: it is form 3, where slot b is a constant
       bank read, so this file's operands are in the wrong place for it
```

`0x241` fits a halfword permute. Taking two selector bits per output half from
bits 1:0 and 3:2 of c (0 a's low, 1 a's high, 2 b's low, 3 b's high), all six
operand sets agree and all four codes appear, though six points aren't a proof.

```
a           b           c           answer      selects
0x03020100  0x07060504  0x76543210  0x01000100  0, 0
0x03020100  0x07060504  0x00004567  0x03020706  3, 1
0x0F0F0F0F  0x33333333  0x55AA55AA  0x33333333  2, 2
0x11111111  0x00000000  0x00000000  0x11111111  0, 0
```

`0x34e` is the getpc pair ggml's assert path uses (see the indirect call
finding).

Found with `pythia/asm/lt_unk11.sass` through `pythia/tools/sprobe`, RTX 4060
Ti. The other thirty-one, predicate and uniform destinations, and anything above
R49 are still open.

### Eight SASS opcodes NAK doesn't name

```
0x003 p2r   0x008 fsel   0x027 imadhi   0x102 fdivchk
0x143 call  0x150 ret    0x944 bra      0x946 meet
```

Six of the nine corpus kernels Latimer still refuses are waiting on `call` and
`ret`, and Mesa has no name for either. `imadhi` came from `mul.hi.s32` against
`mul.hi.u32`, which puts signedness at bit 73.

Found by compiling PTX with the installed driver and differencing related
probes. Each is in `spec/sass/sm70p.spec` with its probe.

### NAK's coverage is easy to undercount

Grepping `sm70_encode.rs` for `set_opcode(0x...)` finds 92 opcodes. Opcodes also
arrive through `encode_alu`, `encode_ualu`, `encode_alu_base` and
`encode_fp16v2_alu`, some are chosen into a local first (`OpFRnd` picks `0x107`
or `0x113` on operand width), and every ALU instruction has an `is_uniform` arm
with its own opcode, where `0x0a4`, `0x0a5`, `0x0bd` and `0x0bf` live. Counted
properly NAK names about 166, and the grep misses 71. My list of opcodes NAK
doesn't name went from twenty-one to twelve to eight from counting Mesa better.
The list got shorter every time I got better at counting.

The form comes off the call site too. `encode_alu_base` picks the three form
bits from where the operands sit, so an ALU opcode is nine bits, but NAK pins
`Src::ZERO` into an unused slot and `legalize` forces some others to a register.
`fmul` reaches forms 1, 4, 5 and 6 and `fadd` 1, 2, 3 and 7, and counting slots
adds four opcodes each that no encoder emits (`sass05` and `sass13` catch it).
`prmt` reaches all seven, since its selector is src1 and its second word src2.
`0x416` is `prmt` with the second word immediate, 13196 times in ggml, from
`prmt.b32 %r3, %r1, 0xABCDEF01, %r4`. The uniform multiplies `0x0a4` and `0x0a5`
reach 1, 2 and 4, and `0x8a4` is in the corpus 875 times. `prmt` and those two
had been undercounted the same way.

Found by reading `sm70_encode.rs` and `legalize` against the driver's output.

### Twenty opcodes Mesa had and Latimer didn't

625 PTX probes turned up twenty opcodes NAK names that Latimer hadn't
transcribed, including `0x017` `imnmx`, `0x113` the 64-bit `frnd`, `0x01b`
`bmsk`, `0x026` `idp4` behind `dp4a`, and the f16 group. `min` and `max` at
`0x217` and `0x817` are `0x017` in forms 1 and 4, and `0x313` is `0x113` form 1.
The `0x817` came from `div.f64` clamping a double's high word with one `max`
then one `min`, and `selp.s32` reaches it because the optimiser folds `setp.lt`
and `selp` over one pair into a min.

Found with the 625 probe cubins in `obj/nvx`, driver 12.6, RTX 4060 Ti.

### Fourteen encodings recovered from the card

`0x014` `sad`, `0x015` `vabsd4`, `0x038` `i2i`, `0x039` `i2ip`, `0x043` `f2ip`,
`0x001` `pmevent`, `0x15c` `bpt`, `0x11c` `barred`, `0x3aa` `isspc`, `0x949`
`brx`, the generic `ld`, `st` and `atom` at `0x980`, `0x985` and `0x98a`, and
the sm70-shaped `ldg`, `stg` and shared atomic coming back on Ada under `.mmio`.

`pmevent`'s operand is a 16-bit mask at 47:32. `pmevent 1`, `3` and `7` set bits
33, 35 and 39, `mask 5` sets 32 and 34, and `mask 0x8000` sets 47. `brkpt` and
`trap` compile to the same word, so neither gets fields. `brx` isn't marked a
branch, because its target is a register and `bra`'s offset field read −48 in
all three kernels. `0x91d` carries a barrier count and index and isn't marked a
wait, since nobody has measured it against `0xb1d`, the whole-block barrier.
`0x51d` is `bar.sync` with its index in a register (see the BAR finding).

Found by differencing driver output, each in `spec/sass/sm70p.spec` with the PTX
that provoked it. Driver 12.6, RTX 4060 Ti.

### What the driver emits that's still unnamed

- `0x9ab` follows every `membar` above CTA scope and never a CTA one, across
  thirteen instances covering `fence.sc`, `fence.acq_rel`, `membar.gl`,
  `membar.sys`, and release stores and atomics at gpu and sys scope. `membar.gl`
  gives a `membar`, an `0x9ab` and a `cctl`. Every field reads zero in all
  thirteen. It's the first `nodecode` in ggml. What it doesn't do is in the
  memory ordering section.
- `0x23d` and `0x27a`, the b1 and fp8 tensor core operations. Four register
  numbers sit where `hmma` and `imma` put theirs and `e4m3` against `e5m2`
  differs in 79:78, but ptxas gave every fragment the same register, so nothing
  was differenced.

Those are all that still decode to nothing across the 625 probe cubins, now the
`cp.async` trio is named. Driver 12.6, RTX 4060 Ti.

### cp.async is three instructions and the card names all three

`cp.async.cg.shared.global` is `0xfae`, `cp.async.commit_group` is `0x9af` and
`cp.async.wait_group` is `0x91a` on sm_89. They were 24552 of the 40714
instructions `make scan` couldn't decode across ggml's 143 sm_89 cubins, `0xfae`
alone 20712. The mnemonics are sass-king's, which saw them on sm_120 and writes
`0x00000000000079af` out for the middle one, and this card emits exactly that.

On `0xfae` the size is 75:73 and moves 4, 8 and 16 bytes through 4, 5 and 6,
where `ldg` reads it. The global offset is twelve bits at 32 and the shared
offset twenty at 44, both two's complement, pinned at plus and minus 16 and 32
and bounded above at 2048 and 32768, past which the driver puts the addend in a
register. The uniform register is 69:64, 63 with no descriptor and 4 with one.
`.ca` sets bit 81 and `.cg` clears it. `cp.async.wait_group N` puts N at 39:38,
matching sass-king's three values on sm_120.

`ldgsts` decodes and refuses. Its global address is 64 bits everywhere here and
in ggml and bits 70 and 76 both track that, but anything that moves either one
moves the descriptor too, so I don't know which is the width. The other two
lower to nothing, as the IR has no asynchronous copy. sass-king records three
`@!PT LDS RZ, [RZ]` ahead of every LDGSTS group, and ggml's flash attention
kernels have them right before the first `0xfae`. Nobody knows why. They're
predicated on `!PT`, so they can never run, and they're there every time anyway.

Found through the driver's JIT. Driver 12.6, RTX 4060 Ti.

### SASS has no divide, and what rcp64h and rsq64h are for

`div.f32` and `div.f64` aren't instructions. The driver builds division from
`MUFU.RCP`, a range check and a call to `__cuda_sm3x_div_rn_noftz_f32_slowpath`,
a separate function in the cubin, which is why cross-function calls block six of
the nine corpus kernels Latimer refuses. `fdivchk` is the range check. The fast
reciprocal is trusted iff `25 <= ea <= 254`, `2 <= eb <= 251` and `-124 <= ea -
eb <= 126`.

NAK names `MUFU.RCP64H` and `MUFU.RSQ64H` and never emits them. For
`div.rn.f64`, `sqrt.rn.f64` and `rcp.rn.f64` the driver writes the approximant
over a hand-made low word, `dfma` refinement, a range test on the high word as
an f32, and a slowpath call, all in `spec/sass/sm70p.spec` beside `redux`. The
guard `ffma R0, RZ, b_hi, r_hi` then `fsetp |R0| > 0x00100000` says b is finite
and its reciprocal normal, since `0 * inf` is NaN and a double's high word read
as an f32 orders the same way. `bra`'s bits 87:89 are a predicate anded with the
guard and bit 15 negates it. The host scales operands into `[1,2)` and never
wants the slowpath.

Found with an exhaustive grid of 65536 launches, and from
`obj/nvx/fdiv_f64.cubin`, `sqrt_f64.cubin` and `rcp_f64.cubin`, checked by
`tests/tnvs.c` (64 lanes by 40 rounds against x86, bit for bit). Driver 12.6,
RTX 4060 Ti.

### What running the NVIDIA host on the card showed

`tests/tnvs.c` runs every operation the nv host lowers on the card against x86
lane for lane. Its first run found these.

- A uniform register in slot b needs bit 91 as well as form 6, per NAK's
  `encode_alu_ureg`, or it's an illegal instruction, so `redux` then `mov Rn,
  URn` had never run.
- NVIDIA's arithmetic gives `0x7FFFFFFF` for a NaN and `f2i` gives `0x80000000`.
  The IR says the quiet NaN and nought, so the host canonicalises after each.
- `fmin` and `fmax` with a NaN answer NaN on x86, which tests order before
  `minss`. `spec/ir/ops.spec` still reads `x < y ? x : y`, and the host follows
  x86.
- `MUFU.SIN` and `MUFU.COS` take turns. `sin.approx.f32` is `fmul.rz` by
  `0x3E22F983` then `mufu`. `spec/sass/lower.spec` lifts a bare `mufu.sin` as
  `fsin %1`, so a guest's `FMUL, MUFU.SIN` reaches x86 as `sin(x / 2pi)`, while
  the nv host emits it bare and round trips it. `MUFU.SQRT` lifted as `fsqrt`
  (correctly rounded in the IR) is the same. Refining on the host made
  `obj/corpus/test_nested.cubin` disagree with the card, so `tests/tnvs.c` sets
  `fsin` and `fcos` aside and holds `fsqrt.f32` to an approximant's tolerance.
- `ex2.approx` and `lg2.approx` have prologues for arguments below -126 and
  inputs below `2^-126` that a bare `mufu` gets wrong, and the host does what
  the driver does.
- `lt_xrun` zeroes a slab it hands out and not one it's given, and the lane
  barriers live there, so reusing your own slab hangs the second wave operation.

Found with `tests/tnvs.c`, driver 12.6, RTX 4060 Ti.

### Four ways hand written SASS goes wrong quietly

- The `delay` field is the whole interlock for a fixed latency instruction. A
  `mov` to R16 with `delay=0x2` then a store of R16 stores the old value, and at
  `delay=0xf` it stores the move. The same pair later on happened to be right.
- `ldg`'s `rp` field (66:64 on `0x981`, negate at 67) must be zero, as in all
  146 loads in `obj/corpus`. PT there makes the load deliver zero.
- A uniform register in slot b needs bit 91. `mov.f6 UR8` with `cx` clear is an
  illegal instruction and `UR8.cx` works, as the driver's `iadd3.f6` writes
  `UR4.cx`. `encode_alu_base` sets 91 on every uniform ALU instruction too ("All
  uniform ALU requires bit 91 set"), so it's `ub` on every uniform ALU entry
  with forms 1, 2 and 4. `umov` goes without, since its form 6 slot b already
  claims 91. Nine `uiadd3` and one `ulea` in the corpus were this.
- A 64-bit destination has to be even. `imad64` into R49 is an illegal
  instruction and into R50 works.

Found writing `pythia/asm/lt_9ab.sass`, `lt_9abmp.sass`, `lt_imadx.sass` and
`lt_unk11.sass` through `pythia/tools/sprobe`, RTX 4060 Ti.

### FMNMX has no stated NaN mode, so the numeric minimum is built from integers

`OpFMnMx` in NAK has a destination, two f32 sources, a min-or-max predicate and
`ftz`, encoded as ALU opcode `0x009` on SM70 and up with the predicate at 87:90
and reached from `nir_op_fmin` and `nir_op_fmax`. Nothing says what it does with
a NaN or how it orders the two noughts. So `fminnum` and `fmaxnum` map each
operand to a monotonic unsigned key (`~x` with the sign set, `x | sign`
without), compare unsigned and apply the IR's three NaN rules with `FSETP` and
`SEL`, twenty-four instructions. The SPIR-V host does the same, because
GLSL.std.450's `NMin` and `NMax` leave two NaNs as "a NaN" and say nothing about
signalling ones.

Found by `gst49` and `gst50`, sixteen patterns through `fminnum`, `fmaxnum`,
`fclass` and `lperm`, 256 answers matching x86 bit for bit on the 4060 Ti in
SASS and through Vulkan.

### Bit 80 of BAR promises that the whole CTA arrives

`barrier.sync 0` and `barrier.sync.aligned 0` differ in bit 80 only, `bar.sync
0` sets it, and `barrier.cta.sync.aligned 0` gives the same word. `bar.arrive`
doesn't set it, `barrier.arrive` with and without `.aligned` match, and both
reductions always set it. Four `bar` in the corpus set it. Latimer runs a block
a lane at a time and ignores it, and its NVIDIA host writes it clear, which the
card accepts (`tests/assay/nv.want`).

```
79:77   mode, 0 sync, 1 arrive, 2 reduce
76:74   reduction, 0 popc, 1 and, 2 or
57:54   barrier index, from bar.sync 8 and bar.sync 15
53:42   thread count
39:32   barrier index in a register, which moves the opcode to 0x51d
```

`bar.arrive` is the word with bit 77 set instead of 80, and `bar.red` sets bit
78 and picks `and` or `or` at 75:74, read back by `barred` at `0x31c`. The count
reached bits 47, 48, 49, 51 and 52 for 32, 64, 96, 512 and 1024, and doesn't
move with a register index. A `bar.arrive` currently decodes as the block
barrier.

NAK's `OpBar` writes nothing but the opcode, and the second half of `impl SM70Op
for OpBar`, for 0x31d, is commented out at `sm70_encode.rs:4253`, naming 76:74
and 79:77 with the same ladders. Anything transcribing NAK mechanically picks up
an encoding Mesa never emits. Latimer names it `barr`, apart from `bar` at
`0xb1d`.

Found by differencing barrier variants through the JIT, and the register form
through `pythia/spec/probe.spec`, `pythia/tools/mkcub` and `sdump -d`. Driver
12.6, RTX 4060 Ti.

### Bit 76 on ldg and stg does nothing I can see

319 of the 347 instructions `tools/ltas` couldn't round trip out of 4344 were
bit 76 on `ldg` and `stg`. It's set on all 146 loads and 173 stores in
`obj/corpus`, clear on every `lds`, `sts` and `ldl`, and set by the JIT on 0x981
and 0x986 for every cache operator, scope and ordering. NAK writes nothing there
(`set_mem_access` puts the type at 73:76, the order at 77:81 and the eviction
priority at 84:87).

```
              76=1        76=0
store         A0000001    A0000002    both arrive
load          5A5A0001    5A5A0001    both read
```

Through 0x0000000B_07000000 a store with it clear still arrives, so it's not an
address size. Clear, a b32 load leaves the next register at DEAD0001 and a b32
store leaves the next words at C0000001, C0000002 and C0000003, so it's not a
width. Both deliver at `ord` 7 and 10. On `lds` and `sts` a 128-bit access still
moves four words. On the message passing rig, 2048 pairs across two CTAs:

```
  b76 load   ord   b76 store   trials   held   stale
      0       0        0         256      73     183
      1       0        0         256      72     184
      0       7        0         256     256       0
      1       7        0         256     256       0
      0       0        1         256      71     185
      1       0        1         256      76     180
      0       7        1         256     256       0
      1       7        1         256     256       0
```

Over four launches the numbers moved by a handful between launches and not
between arms. It's `b76` in `spec/sass/sm70p.spec` on 0x981 and 0x986 at sm80
and later, and the lowering ignores it. The round trip went from 3997 to 4316.

Found with `pythia/asm/lt_ld76.sass` and `pythia/asm/lt_mp76.sass` through
`pythia/tools/sprobe`, RTX 4060 Ti. Still open is what it's for. The driver sets
it on the uniform base form of the global load and store and nowhere else.

### ty 6 is a 128-bit access

`MemType` in NAK's `ir.rs` is U8, I8, U16, I16, B32, B64, B128, written 0 to 6
into `ty` at 75:73 by `set_mem_type`, and 6 was just missing from
`spec/sass/sm70.spec`. `ld.shared.s8` gives 1 where `ld.shared.u8` gives 0,
`ld.shared.s16` 3 where `.u16` gives 2, and `ld.global.v4.u32`,
`st.global.v4.u32`, `ld.shared.v4.u32` and `st.shared.v4.u32` give 6. One `ldg`
and one `lds` at ty 6 each read four distinct words. Those were the four `W060
norule lds` `make scan` reported in `matmul_tile` in
`obj/corpus/test_shared2d.cubin`, on the SASS side, beside sixteen b32 `lds`
that lowered. They lower now as two 64-bit accesses.

Found with the JIT and `pythia/asm/lt_ld76.sass`, RTX 4060 Ti. 7 is unnamed,
since nothing produced it.

### imad, imad64 and lea have a carry in

475 of the 809 round trip misses were bits 87 to 90 on `imad`, `imad64`, `lea`
and `imadhi`. The driver writes 89:87 as 7 and bit 90 as 1, `iadd3`'s idiom
(`x1=89:87 xn1=90`, !PT, no carry). On their own the bits do nothing, 3*5+7 is
22 six times over. Bit 74 is the enable.

```
             90:87   reads      carry
imad         0xf     22         !PT, none      what the driver writes
imad         0x7     23         PT
imad64       0xf     22         !PT, none
imad64       0x7     23         PT
lea x=1      0xf     8          !PT, none
lea x=1      0x7     9          PT
lea x=1      0x0     8          P0, which is false
lea x=1      0x1     9          P1, which is true
```

So bit 74 enables a carry whose source is 89:87 and negate bit 90, and the carry
is the predicate xored with the negate. With 74 set and the carry refused the
answer doesn't change, so 74 isn't slot c's abs. Bit 75 on `imad` is slot c's
negate, where NAK's `encode_alu` puts it. With 74 clear it's two's complement
(3*5 + -7 is 8), with 74 set it's a bitwise not (3*5 + ~7 is 7, 8 with the
carry), and on `imad64` it covers the whole addend pair. Neither reaches `pd` at
83:81, as 0*3 + 0xFFFFFFFF gives 0xFFFFFFFF and a clear predicate six times.

In the corpus 230 `imad64`, 218 `imad`, 14 `lea`, 4 `imadhi` and one `ulea`
write the refused idiom. One `imad64` in `test_umulhi` sets bit 74, taking its
carry from P0, and one `imad` in `test_scratch_big` sets bit 75 to negate a
register, and Latimer was dropping both. IMAD.WIDE.X is how the driver does
64-bit address arithmetic. Bit 75 stays NAK's in `spec/sass/sm70p.spec` and 74,
89:87 and 90 are the probe's, through a new `fields` directive. The round trip
went from 3535 of 4344 to 3997.

Found with `tools/ltas` and `pythia/asm/lt_imadx.sass`, RTX 4060 Ti.

### The shared address stride shifts the register and not the offset

Bits 79:78 of LDS, STS and SATOM are NAK's `OffsetStride`, X1, X4, X8 and X16
written 0 to 3 by `encode_sm75` and shifting by 0, 2, 3 and 4 per
`OffsetStride::shift`, which `legalize_load_store_address` builds by hand when
the encoding can't hold it. Four loads off R0 holding 4 answer 4, 0x10, 0x20 and
0x40, and four off RZ with immediate 4 all answer 4. It was 265600 refusals over
Ollama's `cuda_v12/ggml-cuda.dll`, the biggest in `make scan`, with 120056 loads
and 128701 stores at X4 and 19617 and 52 at X8 and X16 between them.

STS is opcode 0x388 at sm_89, not 0x988. Both rows assemble, the driver emits
0x388 in all 143 cubins, and a 0x988 STS loads and faults the launch with CUDA
error 715. That cost me an hour.

Found with `pythia/asm/lt_str.sass`, journal `obj/nvx/stride.jrnl`, RTX 4060 Ti.

### hadd2 with bit 78 set is a convert

243107 of ggml's 244527 hadd2 set bit 78, NAK's undescribed `f32` flag on
`OpHAdd2`, which `from_nir.rs` never sets. So more than ninety-nine per cent of ggml's
`hadd2` aren't adds. The packed add, multiply and fused
multiply-add come back as the six step rules compute them and the swizzles pick
the half they say. With bit 78 set it writes one f32 (the register above held
its sentinel). Anything but `-RZ` in slot a faults with CUDA 715, and all 243107
are `-RZ` with the swizzle on slot b, which is ptxas's `cvt.f32.f16`. Minus
nought plus x is x under round to nearest and f16 to f32 is exact, so it lowers
in two steps and anything else refuses `nosource`.

For an fp16 source NAK moves slot c's abs and neg from 74 and 75 to 83 and 84
and puts a two bit swizzle at 75:74, where slot a's modifiers would be. The slot
table has `ha`, `hb` and `hc` rows picked by `mods16`. Xx reads the low half
twice, Yy the high half, and the scalar-only value refuses on a packed opcode. A
SASS rule can name `%N.lo16` and `%N.hi16` on a slot (`larg_of` took `%0`,
`%0.base`, `%0.off` and `%0.arg`), the way the GCN side's six step
`v_pk_add_f16` names `%src0.hi16`. hset2, hsetp2 and hmnmx2 stay refused, since
their predicates and nan and xsgn bits sit on 81 to 86 under slot c's swizzle,
abs and neg.

Found with `pythia/asm/lt_h2.sass` over inputs exact in f16, journal
`obj/nvx/hadd2f32.jrnl`, RTX 4060 Ti.

### ssz and dsz are widths on every conversion

`nomod ssz` (1822 kernels) and `nomod dsz` (1687) started at `i2f R22 R6` in
`flash_attn_stream_k_fixup_general`. On the integer side 0 is 8 bits, 1 is 16, 2
is 32, 3 is 64, and on the float side 1 is f16, 2 f32, 3 f64. Signedness is bit
74 for i2f and 72 for f2i, and rounding 0 to 3 is rn, rm, rp, rz.

```
i2f   cvt.rn.f32.u8     ssz 0  dsz 2      f2i   cvt.rzi.s16.f32   ssz 2  dsz 1
i2f   cvt.rn.f32.s16    ssz 1  dsz 2      f2i   cvt.rzi.s32.f64   ssz 3  dsz 2
i2fc  cvt.rn.f32.s32    ssz 2  dsz 2      f2i   cvt.rzi.s64.f32   ssz 2  dsz 3
i2f   cvt.rn.f64.s32    ssz 2  dsz 3      f2i   cvt.rzi.u64.f64   ssz 3  dsz 3
i2f   cvt.rn.f32.s64    ssz 3  dsz 2      frnd  cvt.rmi.f32.f32   ssz 2  dsz 2
i2f   cvt.rn.f64.u64    ssz 3  dsz 3      frnd  cvt.rni.f64.f64   ssz 3  dsz 3
i2f   cvt.rn.f16.s32    ssz 2  dsz 1      f2f   cvt.f64.f32       ssz 2  dsz 3
```

A 32-bit integer into an f32 is always i2fc, 0x045. NTZ on f2i follows the
opcode, set on 0x105 and clear on 0x111 across all fourteen f2i probes
(`cvt.rzi.s64.f32` has an f32 source and takes 0x111 with it clear). frnd never
mixes widths, since `cvt.rmi.f32.f64` and `cvt.rmi.f64.f32` don't compile. Clean
kernels went from 1209 to 1231. ltrt over the 625 probe cubins still round trips
363, with 261 agreeing on the card and the same 12 not. The front end refuses
235 of them instead of 250, and the 15 it passes stop at the NVIDIA host with
`notype` (15 on `cvt`, one each on `fround`, `ffloor`, `fceil` and `ftrunc`),
since that emitter only converts between 32-bit integers and f32 and only rounds
at f32.

Found with 32 probes in `pythia/spec/probe.spec` and `cvtf16s32` and `cvtf16u16`
in `spec/sass/corpus.spec`, named in `spec/sass/sm70p.spec` against
`probed-driver-sm89`. Still open is what an f2i into 8 or 16 bits leaves above
the low bits and where it saturates, and what an i2f into f16 leaves in the
other half, both always followed by a prmt or lop3 (60 kernels for f16), and 49
kernels stopping at `noslot` on an i2f.

### hmma's source type field picks bf16

ggml's 81512 `hmma` carry three settings of `sty` at 83:82, and each kernel's
own PTX, from `fatx -k ptx`, gives the form.

```
kernels  mszl dty sty   PTX form
    574     1   1   0   mma.m16n8k16.row.col.f32.f16.f16.f32
    178     1   0   0   mma.m16n8k16.row.col.f16.f16.f16.f16
    384     1   1   1   mma.m16n8k16.row.col.f32.bf16.bf16.f32
    384     0   1   2   mma.m16n8k8.row.col.f32.tf32.tf32.f32
```

`sty` is 0 f16, 1 bf16, 2 tf32, and `mszl` clear is k8. PTX 9.7.14.5.8 has one
m16n8k16 figure for f16 and bf16, so `spec/ir/frag.spec` adds `nv_h16816bf` and
`nv_h16816bh`, and `mtx15` holds them with elements as an f32's high sixteen
bits (bf16 per 5.2.3). tf32's layout is implementation defined per 5.2.3, so the
384 k8 kernels stop at `matfrag`. Clean kernels went from 2941 to 3197. The top
of the ranking is then `devprint`, `barred`, the tf32 `hmma` and `ulop3`.

Found by counting the words in the ggml pile against `fatx -k ptx`.

### us2r reads a block's index into a uniform register

`us2r` is op 0x9c3 at 21:16 with the index at 79:72, and all 2239 in the ggml
pile read 0x25, 0x26 or 0x27, `gid.x`, `gid.y` and `gid.z` in
`spec/sass/sregs.spec`. A lane's own index can't be uniform, so `lane`, `lid`,
`lmem`, `stack`, `acc`, `smem` or the lane mask refuse `fieldval` on `idx`, and
only `gid`, `gsz` and `lsz` lower. None of the refusing ones occur. That reuses
`fieldval` because all forty numbers in the lowering band of
`spec/why/codes.spec` are taken. `norule us2r` was 1460 kernels. `nomod udst`
(850 kernels, first `ulea R4 R5 R63` in `ggml-cuda-0002.cubin`) was `ulea`'s
field list for `wellf` missing `udst`, which `ushf`, `uimad64` and `uldc` all
carry. Two cub `DeviceReduceSingleTileKernel` names in `ggml-cuda-0032.cubin`
and `0059.cubin` first differ at character 161 of 209, and `lt_xkini` hashed
them cut to 159. Clean kernels went from 1763 to 2941. Every store file the
previous build wrote comes back unchanged, 1652 at the same path and the other
109, all truncated names, differing only in the eight bytes of the key hash.

Found by counting `.text.*` sections in the ggml pile.

### An indirect call in ggml is a device printf

`nodecode 0x34e` and `indcall call` in 1708 kernels each are a `GGML_ASSERT`
abort path. The most mysterious call in the pile was printf.
`flash_attn_ext_f16` does `ldc R0, c[0x4][off]` then `call R0`, and
`off` carries a type 0x2 relocation naming `vprintf`, a constant the loader
patches. A register call now walks back (no branch target between, at most one
`mov` immediate) to the `ldc`, finds `.nv.constant<n>` bare or kernel suffixed,
wants a zero implicit addend, and resolves it. A function with a body becomes an
ordinary call, `vprintf` refuses `devprint`, another undefined external
`nocallee`, and anything unreadable `indcall`. 0x34e builds the return address.
It writes its destination and the register above, high half 0xB everywhere and
low half rising by the distance between sites, which reads as an address. It's
`pcpair` in `spec/sass/sm70p.spec` and refuses `nosource`.

`strayret` in 2045 kernels was entries compiled as a function the launch calls
(`acc_f32` has one `ret` at 0xf70). All 2940 rets in the pile are form 4 with
slot b pointing at the start of their own function. An entry `ret` finishes the
lane now, and one pointing elsewhere or at RZ still refuses. Clean kernels went
from 1231 to 1763. The 1229 store files the old build wrote come back unchanged.

Found from `make scan` over the ggml pile, ltx at `LT_OPT=0` agreeing on the
same kernels at digest c08298ed86ecf69a.

### A cubin says which SM it's for in e_flags

`e_flags` of every cubin the driver's JIT made here is `0x06005904`, with 0x59
(89) in bits 15:8. nvcc's header says which form in `EI_ABIVERSION`. At 7 the sm
is in bits 0 to 7 and 16 to 23, at 8 in bits 8 to 15. sm_70 to sm_90 in ggml are
ABI 7 and sm_120 is ABI 8. `lt_stgt` maps only 89 and refuses `badtgt` naming
the byte, and Every tool used to pass `LT_S_SM89` by hand, the device now says
sm_89 in `LT_CU_SM`, and `tests/layers.sh` fails the build if `LT_S_SM` is typed
outside the mapping. Augur found that module-level `.nv.info` attribute `0x2f`
is the register count, 114 of 114 against `cuFuncGetAttribute` `NUM_REGS`.

Found reading offset 48 of all 86 corpus cubins and `tests/kernels/tri_vadd.cubin` (87
of 87), and the nvcc forms in `obj/crt/eflags.jrnl` against the fatbin entry
header. The low byte 0x04 and high byte 0x06 are still unexplained.

### A cubin has to carry its shared memory size

Without it the cubin loads, `cuModuleGetFunction` succeeds and `cuLaunchKernel`
fails. Same bouncer as before, but this time the bar staff check. The driver-built `obj/corpus/test_shared2d.cubin` has
`.nv.shared.matmul_tile`, SHT_NOBITS, flags 0x43, size 0x800, link 0, info 14,
align 4, 14 being `.text.matmul_tile`'s index, the same info `.nv.constant0` and
`.nv.info.<kernel>` carry. `lt_nvcub` writes it when `k->smem` is nonzero.

Found by building the section and taking it away. With it the 64x64 tiled sgemm
runs and agrees, without it the launch fails.

### Where the dynamic shared window begins

`%dynamic_smem_size` is at c[0][0x2c]. The window's base is the kernel's static
shared allocation rounded up to sixteen bytes, whatever the `.extern .shared`
array's declared alignment. No static shared reads zero, and fixed sizes of 5,
33, 36, 57, 60 and 64 read 16, 48, 48, 64, 64 and 64.

Found by reading the `umov` immediate the JIT bakes in for `mov.u64 %rd,
__dynshmem`, one kernel per size through `mkcub`, sm89 driver. Still open is
whether other targets round differently.

### The sifter's three harnesses seed with different instructions

`--body scav` lifts the driver's words from a hand written PTX template, `--body
ocaml` from one in Booth's OCaml subset, and `--body lat` has Latimer emit the
body. All seed fifty one registers, leave a slot and store fifty six. The
scavenged body seeds with `imad Rd, R255, R255, #imm` and reads the parameter
base that way, and the others use `mov Rd, #imm`, though the PTX asks for
`mov.u32 %r70, 305419896` both times. Latimer's has no `uldc` (`lt_nvstg` names
`URZ` as the descriptor), so it's 58 instructions to the slot against 59.

Found with `pythia/gen/nvs4000.exe --xcheck`. Twenty candidates agree at the
loader (twenty, twenty, twenty), which accepts everything, and nothing has
launched through the two new harnesses.

## NVIDIA memory ordering

### membar at gpu scope doesn't make another SM's write visible

On Ada an acquire lives in the load's own strength field, not in the fence in
front of it. A weak `ldg` that already has the line in its L1 keeps reading the
old value after a `membar` at gpu scope, and the same load at `ord=0x7`, relaxed
at agent scope, never does. The rig is message passing over 512 independent
pairs of CTAs in one launch. The writer stores data, fences and stores a flag.
The reader loads the data first so its L1 holds the old line, waits, loads the
flag, fences and loads the data again.

```
                                  trials   held   stale
membar only,   weak reload           512    130     382
membar only,   strong reload         512    512       0
```

The other two launches gave 155/357 and 134/378, and the strong arm came back
clean 1536 times out of 1536. The two words are 128 bytes apart. At sixteen
apart there were no violations at all, because the flag load refilled the line
holding the data.

Found with `pythia/asm/lt_9abmp.sass` through `pythia/tools/sprobe`, RTX 4060
Ti.

### 0x9ab isn't what makes another SM's stores visible

The same launch runs each arm twice, with `0x9ab` after both fences and
branching over it, and the two can't be told apart.

```
                                  trials   held   stale
membar only,    weak reload          512    130     382
membar + 0x9ab, weak reload          512    137     375
membar only,    strong reload        512    512       0
membar + 0x9ab, strong reload        512    512       0
```

That's 382/375, 357/360 and 378/379 over three launches, so 0x9ab isn't what
turns a fence into an acquire, and the guess that it's an L1 invalidate doesn't
hold up. The arm is picked by a branch because nobody knows whether 0x9ab
honours its predicate. Both arms run in the same launch, next to each other in
dispatch order, on separate address ranges. With the arms on the slowest grid
axis instead, one arm ran entirely before the other and it reported 207 stale
against 376, which was measuring dispatch order.

Written by hand, 0x9ab runs after a `membar` and free standing, and leaves R4 to
R15, UR8, UR9, P0 and P1 exactly as they were. So it writes no register, uniform
register or predicate and has no visibility effect I can see.

Found with `pythia/asm/lt_9abmp.sass` and `pythia/asm/lt_9ab.sass`, RTX 4060 Ti.
Still open is what it's for. It's the most diligent instruction I've never caught
doing anything.

### What the driver does with PTX's cache operators and scopes

Fifty one-instruction kernels through the JIT, read for `ord` at 80:77 and `ev`
at 86:84 on 0x981 and 0x986. The ladder is exactly NAK's `set_mem_order` for
sm80 and later, reached from more of PTX than NAK has words for.

```
                                  ord   ev
ld.global                          0     1     weak, normal
ld.global.ca                       5     1     strong cta
ld.global.cg                       7     1     strong gpu
ld.global.cv, ld.volatile.global  10     1     strong sys
ld.global.nc                       4     1     constant
ld.global.cs                       0     0     weak, first
ld.global.lu                       0     3     weak, last use
ld.global.L1::evict_first          0     0
ld.global.L1::evict_last           0     2
ld.global.L1::no_allocate          0     5
ld.relaxed.cta, ld.acquire.cta     5     1
ld.relaxed.gpu, ld.acquire.gpu     7     1
ld.relaxed.sys, ld.acquire.sys    10     1
st.global, st.weak.global          0     1
st.global.wb                       5     1
st.global.cg                       7     1
st.global.wt, st.volatile.global  10     1
st.global.cs                       0     0
st.relaxed.cta, st.release.cta     5     1
st.relaxed.gpu, st.release.gpu     7     1
st.relaxed.sys, st.release.sys    10     1
```

Relaxed and acquire at one scope give the same word, and so do relaxed and
release, so the field carries scope and strength and no direction. `ld.mmio` and
`st.mmio` leave the uniform form for 0x381 and 0x386 with 12 in the same four
bits.

Found through the driver's JIT, driver 12.6, RTX 4060 Ti.

### Every SASS access was reaching the IR as weak

The lowering rule's `mod` on a load is the access width, so `mann` looked the
width up in the ordering table, found nothing and returned weak at lane scope.
Every global load, store and atomic out of a cubin arrived that way, so a
`LDG.E.STRONG.GPU` said nothing about who could see it and the NVIDIA host wrote
`ord` 0 back out where the guest had 7.

`spec/sass/mem.spec` is the table now, address space, `ord`, `sco` and what
they're worth, ranged over targets. NAK's `set_mem_order` is both halves. Below
sm80 the strength is two bits at 80:79 and the scope two bits at 78:77, and from
sm80 they're one four bit ladder at 80:77. Strong at CTA, GPU and system are
relaxed at group, agent and system. Weak and Constant are weak at lane, since
neither states an ordering. The SM scope NAK comments out, the eleven unnamed
values of the sm80 ladder and mmio at both widths refuse with `nosource`. mmio's
strength and scope are known (12 is `ld.mmio.relaxed.sys.global`), but an mmio
access has to happen exactly once and can't be merged or elided, and the IR has
no word for that. Shared and local carry no field, and NAK asserts both are
Strong(CTA) where the encoders for 0x984 and 0x983 would have written one.

Found by `slow121` to `slow124` at sm89 and sm70, all of which fail on the tree
before the change.

### Store buffering only interleaves with fences in it

Store buffering with a sequentially consistent fence between each store and the
load after it gives two outcomes on the card. Without the fences it gives one,
every time.

```
                                   r0=1 r1=1   r0=0 r1=1
sbfence, one workgroup, two waves       364         916
sbfence, two workgroups                 493         787
sb, every placement                       0        1280
```

Plain `sb` was 12800 of 12800 in a longer run. Both threads of `sb` are two
memory operations, so the window where they can overlap is a few cycles and
nothing ever falls in it. `MEMBAR.SYS` is slow enough to hold it open. `r0=0
r1=0`, which Fence-SC forbids, never showed under the fences, and the weak
outcome never showed without them. Two lanes of one wave on different sides of a
branch are serialised by the exec mask, so that placement gave one state in 1280
and measures nothing. A harness with no stress in it measures how long a kernel
takes, which is why litmus7 has per-thread delays and memory pressure.

Found with `make litmus` against `spec/mm/ptx.model`, whose allowed sets
`gen/ltherd.ml` computes. RTX 4060 Ti, sm89, 64 instances by 20 rounds, 1280
runs a placement. Still open is what store buffering does once the harness can
hold the window open on purpose.

### The wave64 exchange needs a membar before its barrier

`nvs10` failed about one run in five under load and maybe one in two hundred
idle, always the same way. `ballot.u64` came back with the low half zero and the
high half right, on lanes 32 to 63 and no others, and the count was always a
multiple of thirty-two (`96 lanes disagree` is three of forty rounds each losing
one warp, and one run printed 64 for two rounds that each lost lanes 32 to 63).
The half is exactly zero, so it's shared memory not yet written in this launch,
since every round is a launch and the card hands out a scrubbed window.

`wxwarp` stores a warp's half, meets the other warp at a named barrier and loads
both halves back. The low half is loaded first, so warp one, which doesn't own
it, reads it early. Swapping the loads moves the whole failure to lanes 0 to 31
and leaves the rate alone. The barrier is fine. `lt_nvbrs` writes the same word
the JIT writes for `bar.sync %r, 64`, register number aside, and that barrier
held two warps skewed by two hundred thousand loop iterations over 12800 thread
iterations.

A `membar` at CTA scope in front of the barrier closes it. 94 failing runs in
480 became 0 in 960 (264 bad rounds in 595200 launches against 0 in 1190400),
and the unpatched tree still failed 59 in 320 right after. Two `nop` in the same
place also give zero, because the window is one instruction wide, so the rate
can't separate the fence from the delay. Nops after the exchange leave it
failing at 46 in 480, so the window is store to load.

Found with `nvs10` on the RTX 4060 Ti, driver 12.6. The driver's own `STS BAR
LDS`, built through `cuLinkComplete`, wouldn't reproduce it in 1228800 thread
iterations, with or without a trailing barrier and with four global loads in
flight, and why Latimer's sequence fails and that one doesn't is still
unexplained.

### BAR.SYNC orders memory at CTA scope on its own

PTX 9.7.13.1 gives `bar.sync` two guarantees. Prior accesses are performed
relative to every participating thread when it completes, and no new access is
requested before it completes, which is a release and an acquire at the scope of
the participants. Through the JIT, `st.global; bar.sync 0; ld.global` comes out
as `STG BAR LDG` with no membar and both accesses at `ord` 0, so the barrier
carries CTA scope ordering itself. The driver isn't just declining to emit
fences, since `membar.cta` and `fence.acq_rel.cta` there each give one `membar`
and `membar.gl` gives `membar`, `0x9ab` and `cctl`. NAK pairs `OpMemBar` with
`OpBar` wherever a NIR barrier names a memory scope, which is conservative.

`spec/ir/ops.spec` gives `bar` no ordering and no scope, so `LT_IR_BAR` was
right to lower to a bare `bar.sync`, and `lower bar any mod sync -> bar` and
`lower bar none -> bar` were dropping the ordering. The PTX and SASS front ends
now lower a barrier to `fence @release.group ; bar ; fence @acquire.group`, and
a lowering step can name an ordering and a scope (the mode slot in `lt_lstep_t`
is sixteen bits now). AMDGCN keeps a bare `bar`, because `s_barrier` orders
nothing and its `s_waitcnt` does. The cost is in the benchmarks section.

Found through the driver's JIT, driver 12.6, RTX 4060 Ti, and PTX 9.7.13.1.
Nothing here provoked a failure, since `ltrt` launches one block of one thread.

## PTX and the driver's JIT

### ptxas turns two very different compilers into the same words

Twenty four of thirty probes, written once as hand written PTX in the nvcc
register and once as OCaml through Booth, come back as the same SASS. The hand
written kernel has one `.param`, a prologue of eight loads the driver dead codes
away, `add.f32` and `ret;`. Booth emits per element `add.u64` address
arithmetic, `add.rn.f32`, `$BB` labels and `exit;`. The JIT makes both into the
same seven instructions.

The six that differ all have a reason outside the driver. `Kernel.sqrtf` and
`rcpf` are the approximate forms and lower to one `mufu`, where `sqrt.rn` and
`rcp.rn` expand to a thirty two instruction Newton refinement. Booth multiplies
by `1/2pi` and then `2pi` before `sin.approx`, and ptxas won't fold the pair
because `mul.rn` doesn't reassociate. Two are the second `.param` a conversion
needs, since the kernel subset won't read one array as `f32` and write it as
`i32`.

Found with the Extractor and type checker (`pythia/gen/nvo5000.ml`) against
`pythia/spec/oprobe.spec`, comparing `sdump` row for row against `obj/nvx` built
from the same names in `spec/sass/corpus.spec`. Driver 12.6, RTX 4060 Ti, sm_89.
Still open is whether it holds near a rounding mode or a denormal, since every
probe is one operation on normal values.

### Booth reaches encodings the hand written probes never did

`umov` 0xC82, the constant bank form of `imad` 0xA24 and `imad64` 0x625 appear
in OCaml sourced probes and in none of the 654 hand written ones. Every hand
written probe takes its address from one `ld.param.u64` and indexes it by a
constant, so none does 64-bit index arithmetic or reads a warp uniform value.
Four OCaml probes computing `block_id * block_dim + thread_id` produce all
three. The hand written side is still much wider (166 distinct opcodes against
69, three of the 69 outside the 166), and six of its opcodes are unnamed against
none of the OCaml side's, because the kernel subset has no f64, no 64-bit
integers, no fp8 and no warp intrinsics.

Found by taking distinct opcodes across 678 cubins in `obj/nvx` against 48 in
`obj/nvo`.

### The PTX ISA specification was on this disk the whole time

This one's embarrassing. I'd written the layout half of HMMA up as unanswerable, because the PTX document
I was using was a five hundred and ninety line summary with no fragment tables.
There are three PTX files in `$D/nvidia` and the third is `ptx_isa_9.2.pdf`,
twenty megabytes, release 9.2, whose 9.7.14.5 is thirteen subsections of exactly
those tables. `spec/SOURCES.md` names the PDF as the ISA now and the two
markdown files as notes.

Twenty megabytes. Sitting there. The whole time. Also, in case you don't follow
my work, I have like 50GB of everything from GPU ISAs to World War 2 German
computing manuscripts and Soviet adventures into whack ass computers.

With the tables, a shape row in `spec/ir/matrix.spec` can't state an `mma.sync`
fragment, and it's `dl` that fails. Every table but the m8n8k4 pair uses
`groupID = %laneid >> 2` and `threadID_in_group = %laneid % 4` and builds one
index from each. m8n8k4 puts four independent products in one instruction and is
out already. m8n8k16's A is `row = groupID` and `col = 4 * threadID_in_group +
i`. The descriptor has `first = l % dl`, the low bits of the lane, and the lane
only reaches `second` through `l / dl`. NVIDIA puts the row in the high bits and
k in the low two, and there's no `dl` for which `l % dl` is `l >> 2`. m16n8k16
fails twice over. Its A has `row = groupID` for elements 0, 1, 4 and 5 and
`groupID + 8` for the rest, and `first` takes no element term. Its D has `col =
2 * threadID_in_group + (i & 1)`, which wants a coefficient on the lane digit
and an element term in `first`.

A descriptor for both vendors would be mixed radix, the lane and element indices
each cut into digits, each digit with a coefficient into `first` and into
`second`. Every row today is that with two lane digits and one or two element
digits, and every `mma.sync` shape is two lane digits and two or three. It would
also reach the SPIR-V and NVIDIA hosts, which both read `dl * (k / eb)` as a
constant lane offset. Nothing changes on the NVIDIA side yet, since no front end
produces an NVIDIA shape (PTX `mma.sync` has no rule and SASS `hmma` decodes and
lowers to nothing), and `gst41` to `gst45` still run all four input types on the
4060 Ti with the scalar lowering.

Found by reading `ptx_isa_9.2.pdf` 9.7.14.5. `obj/nvx/hmma.jrnl` isn't in this
checkout (`obj/` is untracked), so the six hmma kernels would need to go back
through `pythia/tools/mkcub`.

### A nested scope in PTX is a call

`subscope` was the biggest bucket `pscan` had over Booth's ggml PTX, 1589 of
2776 refused functions. A nested scope is how PTX writes any call with
parameters, so what couldn't be read was the call. Over a later Booth, which had
moved on from ef30796 and takes 66 of ggml's 67 translation units (only
`mmq` refuses), kath 82a7e8e on llama.cpp d08c787:

```
    66 files, 5019 functions, 5018 entries, 2243 lowered clean, 2776 refused

     fns  count  before                            after
    1589   1589  W028 subscope
    1157   1157                                    W029 devprint vprintf
     768   1536  W060 norule ldmatrix.sync.m8n8.x4  unchanged
     432    432                                    W031 calllive calc_nwarps
     384    384  W060 norule bar.red.or.pred        unchanged
      22     22  W060 norule rsqrt.approx.f32       unchanged
      12     12  W091 nomatrix wmma                 unchanged
       1      1  W060 norule st.param.u32           unchanged
```

1157 are a `GGML_ASSERT` abort path, a `vprintf` then `trap; exit;`. `vprintf`
is `.extern .func`, because device printf is a ring buffer in device memory the
host drains after a launch. The other 432 call `calc_nwarps`, whose body is in
the module and whose result is read. 5.1.6 says PTX should assume nothing about
where a `.param` sits, and 7.1 puts the `ld.param` straight after the call, so a
bounded scan forward decides whether the result is read (`callflat` dead,
`calllive` live, `indcall` for a target in a register, `devprint` for `vprintf`
either way). The trap matters. A nested `}` used to end the element walk, which
handed `lt_pkern` an end of body two statements early, and a kernel lowering
clean without its trap would run past a failed assertion. `ptx70` to `ptx72`
hold that. A throwaway build letting a dead-result `vprintf` lower to nothing
took the corpus from 2243 clean to 3400 with none of the 1157 hitting a second
refusal.

Found with `pscan` and PTX ISA 5.1.6 and 7.1.

## AMD's ISA, gfx9 to gfx12

### A FLAT offset is unsigned and a GLOBAL one is signed

A FLAT access takes its whole address from the VGPR pair and has no SADDR.
llvm-mc assembles `global_load_b32 v1, v[2:3], off offset:-1` on gfx1100,
refuses the same offset on `flat_load_b32` (it wants a 12-bit unsigned), and
disassembles the same 13-bit field as 8191. So sharing the GLOBAL path would be
8192 bytes out whenever the top bit is set. FLAT resolves against the LDS and
scratch apertures on hardware, and Latimer lowers a generic access to `load` as
`spec/ptx/lower.spec` does. VCCZ is the bit saying whether all of VCC is zero
for the current wave size (rdna4-isa 3.4.7), so `s_cbranch_vccz` and
`s_cbranch_vccnz` are wave wide, a `vany` over `%vcc` with a `bnot` on the zero
side.

Found by putting the offset to llvm-mc both ways at both formats.

### The DS offsets mean two different things

For a single address DS instruction OFFSET0 and OFFSET1 are one unsigned 16-bit
byte offset, `addr = VGPR[ADDR] + {INST1, INST0}`. For the two address forms
they're separate indices, `MEM[ADDR + OFFSET0 * 4]` and `MEM[ADDR + OFFSET1 *
4]` at 32 bits, by 8 at 64, and the st64 forms by 64 again. `ds_read_b32 v1, v2
offset:0x1234` encodes as `[0x34,0x12,...]`, low byte in OFFSET0. The second
address of a two address load is one register up at 32 bits and two at 64. That
puts `ds_read2_b32` at two steps and `ds_read2st64_b32` at four, and
`ds_read_b96` refuses `wide128`. `group_segment_fixed_size` goes into
`lt_blk_t.smem` now, where it used to stop at `lt_gkd_t.groupsz`.

Found from rdna2-isa 12.13 and llvm-mc at gfx1030, 45 rules and 4 refusals,
taking the gcn table from 645 to 690.

### ds_bpermute returns zero from a lane that's off

RDNA4 12.5.2 says three things about `ds_bpermute_b32` CDNA3's document doesn't.
EXEC is honoured for reading the source as well as writing, an out of range
index wraps (bits `[6:2]` on wave32, `[7:2]` on wave64), and a disabled lane
reads as zero. The IR's fallback for a lane that's off is zero for some rules
and the lane's own value for others, so `lperm` copies EXEC into a VGPR, shifts
by the source lane, tests bit zero and picks with `v_cndmask_b32`, eight
instructions. The MI300 guide's Table 56 gives `returnVal = LDS[thread_id]` and
says nothing about EXEC, and the test is right whatever a part returns.

Found from rdna4-isa 12.5.2 and the MI300 guide.

### A wide scalar load can overwrite its own address on gfx1200

`s_load_dwordx4` and `s_load_b128` were two loads both reading `%base`, which
breaks when the destination overlaps the base. gfx942 and gfx1100 load kernarg
pointers above the pointer. gfx1200 emits `s_load_b96 s[4:6], s[0:1], 0x10` then
`s_load_b128 s[0:3], s[0:1], 0x0`, and the tiled sgemm segfaulted on x86. Every
rule reading `%base` twice now starts `mov %t, %base` (both wide scalar loads,
`s_load_b96`, the 128-bit DS reads and the eight two address DS reads).
`s_load_b96` is a 64-bit and a 32-bit load eight apart, with `%f.hi` biased by
the rule's type as `spec/gcn/lower.spec` said.

Found by `gcn65`, `gcn67` and `gst23`.

### RDNA4 puts the workgroup id in TTMP

gfx1200 doesn't use the rsrc2 bits `lt_gpre` seeded from. RDNA4 3.5.3.4 Table 12
says every compute wave starts with TTMP9 holding work-group Grid X and TTMP7
holding `{Z[15:0], Y[15:0]}`, and LLVM reads them there (`s_lshl_b32 s7, ttmp9,
4` at gfx1200 where gfx1100 reads `s14`). LLVM reads TTMP7 whole for Y without
masking Z, so a three-dimensional grid on silicon wants a look. The SPIR-V back
end caught the undefined id with `noslot`, and `tseed` writes both now, gfx1200
only. 143 of the 285 gfx1200 kernels read TTMP9.

Found by `gst22` and `gst23`, from rdna4-isa 3.5.3.4.

### gfx1200's split barrier collapses onto the wait

Every wave's `s_barrier_wait` follows its own `s_barrier_signal`, so all waves
at their wait means all have signalled and `bar` on the wait never releases
early. It gives up the overlap RDNA4 allows and a wave signalling and leaving
without waiting, which RDNA4 says waves shouldn't do. That's Bar# -1 only. A
named barrier refuses `fieldval` (193 in ssrc0 for the signal, the inline
constant for -1, 0xFFFF in simm16 for the wait), and `s_barrier_signal_isfirst`
refuses `noname`. LLVM 18.1.8 always emits the two adjacent at -1.

Found by `gcn64` and `gst23`, rdna4-isa 5.6, and llvm-mc at gfx1200.

### s_sendmsg message 3 means two things

`s_sendmsg` is a nop for `MSG_DEALLOC_VGPRS`, and llvm-mc prints message 3 as
`MSG_GS_DONE` at gfx900, gfx942 and gfx1030 and as `MSG_DEALLOC_VGPRS` from
gfx1100. A rule can test a literal field now (`when <field> <cmp> <value>`, with
`=` `!=` `<` `<=` `>` `>=`), strict on all sixteen bits of SIMM16 and ranged `in
gfx1100..`, and anything else refuses `fieldval`. `s_sendmsg` alone was 143
kernels a target.

Found by `gcn63` and llvm-mc. 726 gcn lowering rules, up from 690.

### An xor into EXEC is the else half

LLVM writes the else on RDNA as `s_and_saveexec_b32` into a scalar then
`s_xor_b32 exec_lo, exec_lo, <that scalar>`. EXEC is inside the saved mask by
then, so it's `elseexec`, the same as `s_andn2_saveexec`, and the b64 spelling
is the wave64 form. Four kernels a target at gfx1030 and above, all if-else from
a ternary, were stopping on it.

Found by `gcn66`, rdna4-isa 16.1.

### RDNA3.5 has a scalar float ALU

`s_add_f32` and family arrive at gfx1150, written in RDNA4 as `D0.f32 = S0.f32 +
S1.f32` and so on. Add, subtract, multiply, fused multiply accumulate, four
roundings and fourteen compares are one step each, the four 32-bit converts two,
and only the compares touch SCC. Both minimum families stay out like `v_min_f32`
(NaN and signed zero cases `fmin` disagrees with), the f16 forms because nothing
says what the other half holds, and `s_fmaak_f32` and `s_fmamk_f32` for their
literal, like `v_madmk_f32`.

Found from rdna4-isa 16.1 and 16.3.

### What gfx942 and gfx1100 can't do in f64 and bf16

`v_log_f64` is invalid on both (llvm-mc suggests `v_log_f16`), `v_cvt_f16_f64`
is invalid with no suggestion, and `v_fma_bf16` and `v_cvt_pk_bf16_f32` are
invalid, matching the CDNA3 guide's bf16 arithmetic being only the matrix
instructions and one packed atomic. So `cvt.f16.f64`, `cvt.bf16.i32` and
`fma.bf16` are `dblrnd` and `LT_EBAD` (not `LT_EHOLE`) as on x86, aarch64,
RISC-V and NVIDIA. `flog2.f64` stays a refused hole, and SPIR-V refuses it
because GLSL.std.450's `Log2` takes 16 or 32-bit floats only.

Found with llvm-mc at both targets.

### What's left in the RDNA corpus

`tools/gcorpus.sh` builds 2138 kernels over eight targets, 285 each at gfx1100,
gfx1150, gfx1151 and gfx1200. Kernels refusing nothing went from 130 to 268 at
each of those four and from 1306 to 1866 overall. What's left at gfx1100 and
gfx1200 is gfx942's list (`v_readfirstlane_b32`, the f64 division sequence,
`v_bfe_u32`, `v_sin_f32`, `s_load_b512` refusing `wide128` like
`s_load_dwordx16`, and `v_min_f32` and `v_max_f32` by decision). `0x1e020702`
and `0x20020702` at gfx1200, both VOP2 from Booth, don't decode, and LLVM
18.1.8's disassembler prints them as `.long`.

Found with `tools/gcorpus.sh`, LLVM 18.1.8.

### An MFMA that comes in goes back out as one

Eight of the ten shapes in `spec/ir/matrix.spec` have a gfx942 opcode and all
emit (`v_mfma_f32_16x16x4_f32`, `_32x32x2_f32`, `_16x16x16_f16`, `_32x32x8_f16`,
`_16x16x16_bf16`, `_32x32x8_bf16`, `v_mfma_i32_16x16x32_i8`, `_32x32x16_i8`,
from `spec/gcn/mai.spec`). A guest MFMA lowers to one matmul an accumulator
register, four at 16x16 and sixteen at 32x32, and the emit finds the run (same
shape, indices in order from nought, same A and B, no label, branch or exec
operation between). `mfma_tile` comes out as one `v_mfma_f32_16x16x16_f16` and
`mfma_big` as one `v_mfma_f32_32x32x8_f16`. cdna3-isa 7.1 wants a run's first
register aligned to its length, so the accumulator goes through scratch, C in
and D out. cdna3-isa 7.5 asks two wait states from a VALU write to an MFMA read
and nineteen from an MFMA write to a VALU read (the sixteen-pass row), so it's
`s_nop 15` and `s_nop 2`.

Found by `gst37` and `tests/assay/amd.sh`, 258 instructions through llvm-mc. It
hasn't run, since there's no AMD card here.

### gfx1100's WMMA layout

The RDNA3 guide is `rdna3-shader-instruction-set-architecture-feb-2023_0.pdf`,
3262339 bytes, sha256
`d87bdd09e85839e86c1374b5485f76c57cbb81a3bfbd4eb8a5ab197509151a72`, titled
`"RDNA3" Instruction Set Architecture: Reference Guide`. `docs.amd.com` is a
FluidTopics portal whose links resolve to a JavaScript shell, so GPUOpen's URL
and the
`developer.amd.com/wp-content/resources/RDNA3_Shader_ISA_December2022.pdf`
`AMDGPUUsage.rst` cites both return the same 2575 byte HTML page. `GET
/api/khub/documents` lists all 14130 documents and `GET
/api/khub/documents/<id>/content` returns the file, id `UkT_UPQL21KfKAMUBFnZTw`.

Section 7.9 (7.12 is RDNA4's) gives the layout as a figure on page 75 and no
formula, so `pdftotext` gets the caption only and the page has to be read as an
image. At M = N = K = 16:

```
A, column major     lane l holds A[l % 16][k] for every k, one item each,
                    two items to a VGPR at sixteen bits, v0 through v7
B, row major        lane l holds B[k][l % 16], laid out the same way
C and D, row major  wave32, VGPR e of lane l holds D[2e + l / 16][l % 16]
                    wave64, VGPR e of lane l holds D[4e + l / 16][l % 16]
```

Lanes 16-31 hold the same A and B as 0-15, and 32-63 repeat it at wave64. AMD's
matrix instruction calculator (MIT, 1.3.2), `-a gfx1100 -w 32 -i <op> -A -M -c`,
agrees on all 21504 cells of A, B and D for the six opcodes at both widths, and
the eight and four bit forms rest on it alone.

```
w 32   a 16 16 0 0   b 16 16 0 0   d 16 1 1 2
w 64   a 16 16 0 0   b 16 16 0 0   d 16 1 1 4
```

`cg` at nought means a lane group holds all of k. A lane holds sixteen elements,
not `m * k / w`, so `na` and `nb` are `eb`. A lane's slice of A is `v[0:7]`, 256
bits, so a matrix operand names the first of a run (value `e * width / 64`,
shift `e * width % 64`, little-endian), and `xstp` in the launch block is eight
on x86, aarch64 and RISC-V. gfx942 slices are sixty-four bits (`a 16 4 4 0`),
and `obj/assay/amd.gfx942.bin` is the same 22628 bytes as at 526d42e.

Six rows went in for the three opcodes whose accumulator is a whole register an
element, both widths, 10752 cells against the calculator.
`v_wmma_f16_16x16x16_f16` and `v_wmma_bf16_16x16x16_bf16` write sixteen bits
into a register's low half and refuse at code 139 `matacc`.
`v_wmma_i32_16x16x16_iu4` fits two VGPRs and refuses `mattype`, the IR's
narrowest type being eight bits. `tests/mtx.want` still reads `hole` for
`matmul` on the three GPU columns, since `tmtx` builds a wave32 block. `matwide`
(137) is gone. A rule's wave is a `w32` or `w64` mod read off the block,
`matwave` without one. On the AMD host `ivals` and `costs` walk the whole run
and a spilled member refuses `nohreg` through `mheld`, and `gst51` and `gst54`
pin a member defined between two others (eight `matmul` sharing one A run give
eight `v_wmma_f32_16x16x16_f16`).

Found with the calculator, `tests/assay/amd.sh` (271 instructions at gfx1100,
274 at gfx942), and `gst55`, the wave32 `m16n16k16f16r32` shape on x86 with all
256 answers matching C. The AMD emit hasn't run.

## ROCm, the KFD and amdgpu

### ROCm maps its memory on the render node

`fmm_map_to_cpu` in ROCR-Runtime `libhsakmt/src/fmm.c:1504-1519` mmaps VRAM, GTT
and imported buffers on `gpu_mem[id].drm_render_fd`, `/dev/dri/renderD128`. Only
the doorbell page, the MMIO remap page and a legacy events path current kernels
reject are mmapped on `/dev/kfd`. `hsaKmtOpenKFD` fails if the render node won't
open for a node with a nonzero `gpu_id` (`topology.c:686-705`), so
`libdrm_amdgpu`'s `amdgpu_device_initialize` has to work and hand back usable
GEM offsets.

ROCm 5.7.1 and 6.2.4 both ask the KFD for these fourteen, in order, for
`hsa_init`, a queue and a load.

```
GET_VERSION  GET_PROCESS_APERTURES_NEW  ACQUIRE_VM  SET_MEMORY_POLICY
ALLOC_MEMORY_OF_GPU  MAP_MEMORY_TO_GPU  SET_XNACK_MODE  GET_CLOCK_COUNTERS
CREATE_EVENT  SET_SCRATCH_BACKING_VA  CREATE_QUEUE  AVAILABLE_MEMORY
SET_EVENT  WAIT_EVENTS
```

A failed queue adds `UNMAP_MEMORY_FROM_GPU`, `FREE_MEMORY_OF_GPU` and
`DESTROY_EVENT`. The render node gets `GET_CLIENT`, `VERSION` twice and
`AMDGPU_INFO` three times (`ACCEL_WORKING`, `DEV_INFO`, and `READ_MMR_REG` for
`GB_ADDR_CONFIG`, read unconditionally at `amdgpu_gpu_info.c:220`, whose failure
fails agent creation). 6.2.4 makes two `CREATE_QUEUE` calls, the program's and
`GpuAgent`'s blit queue, and asks `AVAILABLE_MEMORY` once a queue. tinygrad's
mockgpu intercepts ten, the usual quoted number. `SET_TRAP_HANDLER` is skipped
on gfx11 without exception debugging (`amd_gpu_agent.cpp:1808`),
`RUNTIME_ENABLE` below minor 13 (`hsaKmtRuntimeEnable` returns `NOT_SUPPORTED`
without the ioctl below minor 13 or without `DebugSupportedFirmware`, and
`KfdDriver::Init` tolerates it), and `GET_PROCESS_APERTURES` is the fallback.
`SET_XNACK_MODE` is the only one of the twenty-two the device doesn't answer
that gets asked, and its `-ENOSYS` is tolerated. `SMI_EVENTS` and `DBG_TRAP`
aren't on the path, and `GET_TILE_CONFIG` refuses `knoioc` on the llama-cli path
and the runtime carries on.

The handshake only demands `major == 1`. Minor gates `AVAILABLE_MEMORY`,
`RUNTIME_ENABLE`, event ages and contiguous allocation at 9, 13, 14 and 16. At
minor 8 `hsaKmtAvailableMemory` returns `NOT_SUPPORTED` without an ioctl
(`memory.c:210`), `GpuAgent::ReserveScratch` asserts on it
(`amd_gpu_agent.cpp:533`) and the first `hsa_queue_create` aborts, so the device
answers for minor 9.

Found reading ROCR-Runtime at `9509af4b982420ba27465c537d6df0a1ab217416` and
Linux master, then running 5.7.1 and 6.2.4's `libhsa-runtime64` and `libhsakmt`
under `LD_PRELOAD=libpassing.so` in WSL with `tools/rocr.c` and `LT_TRACE=1`.
Still open are the other twenty-one refusals, and whether minor 13 or above
changes it.

### The KFD dispatches on the ioctl number alone

`kfd_chardev.c:3567` and `:3653` switch on `_IOC_NR`, ignore size and direction,
and zero-fill a short argument. libhsakmt ships its own `kfd_ioctl.h` pinned at
minor 17 whose `create_queue` argument is four bytes shorter than upstream's, so
mismatched headers are routine, and a model switching on the full request value
matches nothing.

Found reading the kernel and both headers, and re-deriving all 38 `AMDKFD_IOC_*`
numbers from the asm-generic encoding against the measured values.

### RUNTIME_ENABLE never gated a queue

`p->runtime_info.runtime_state` is read at lines 2908, 2976 and 3143 of
`kfd_chardev.c` (`runtime_enable`, `runtime_disable`, the debug trap path), and
`kfd_ioctl_create_queue` at line 338 reads none of it. Its gates are
`kfd_process_device_data_by_id` and `kfd_bind_process_to_device`, wanting a
device binding with an address space, which `kfd_ioctl_acquire_vm` at line 1006
makes. Palare's `lt_dvqn` had gated on `d->run`, so `hsa_queue_create` refused
`knorun` and the runtime reported 4104. `knovm` covers it now.

Found reading `k_kfd_chardev.c`. Still open is what happens if `RUNTIME_ENABLE`
arrives after a queue exists.

### What hsa_init needs from the topology tree

The runtime needs four properties. `simd_count` decides whether a node is a GPU
(`amd_topology.cpp:328`, `NumFComputeCores != 0`), and without it `hsa_init`
reports one CPU agent. `gfx_target_version` names the ISA when the device id
isn't in ROCT's table. `drm_render_minor` names the render node, or
`hsaKmtOpenKFD` drops the node. `lds_size_in_kb` sizes the LDS bank ROCT
synthesises (`topology.c:2283`), and a zero bank is dropped by
`GpuAgent::InitRegionList`, then `AqlQueue` asserts "No group region found"
(`amd_aql_queue.cpp:210`). `simd_per_cu` is divided by and is a named constant.
The rest (`max_waves_per_simd`, `wave_front_size`, array counts, caches, SDMA
count, firmware versions) is read and not needed for a queue.

`gfx_target_version` comes from `kfd_device.c` and `drm_render_minor` from
`drm_drv.c`. `simd_count` and `lds_size_in_kb` come from IP discovery's
`gc_info` (`amdgpu_discovery.c:1428`, `gfx_v11_0_get_cu_info`), so Palare
refuses them unless the operator states them, as in
`LT_TOPO=simd_count=384,lds_size_in_kb=64` with provenance `operator`, and then
the runtime reaches a queue and a loaded code object.

Found by `gen/mkkern.py` over Linux v6.6 and the 5.7.1 run.

### HIP divides by the wave front size before ggml sees a device

`llama-cli` on ROCm 7.2.4 dies with SIGFPE in `ggml_cuda_init`, a `div %ecx` at
offset 0x9ac8e of `libamdhip64.so.7.2.70204` with the divisor zero, just after
it copies the device name. The divisor is `wave_front_size`, which Linux reads
from `gc_info` v2 `gc_wave_size` (`k_discovery.c:2071`), and a refused property
reaches the runtime as zero. Palare refuses it with `knotopo` like the rest of
that table.

Found with a gdb backtrace and register state, stating each refused property in
turn under `./latimer`. Still open is the gfx1100 value and what else the
runtime divides by.

### ROCm 5.7.1 refuses code object v6, and 6.2.4 loads it

`tests/kernels/tri_vadd.hsaco` has `EI_ABIVERSION` 4, code object v6. 5.7.1's
`AmdHsaCode::GetCodeObjectVersion` (`libamdhsacode/amd_hsa_code.cpp:463`) stops
at `ELFABIVERSION_AMDGPU_HSA_V5`, so `hsa_executable_load_agent_code_object`
returns `HSA_STATUS_ERROR_INVALID_CODE_OBJECT` without an ioctl, and clang 18 at
`-mcode-object-version=5` gives a file that loads. Without
`UFFD_FEATURE_EXACT_ADDRESS` a `userfaultfd` write protect fault reports the
page and not the slot, so every ring looks like doorbell zero. `UFFDIO_REGISTER`
with `UFFDIO_REGISTER_MODE_WP` works on 6.6.87.2-microsoft-standard-WSL2 and the
doorbell page registers without a `kdbell` refusal.

A later 6.2.4 run hung in `hsa_executable_freeze` having rung nothing, 189 trace
lines ending at an `ALLOC_MEMORY_OF_GPU` and its mapping, unchanged over four
hundred seconds. `make rocr` links `-lhsa-runtime64` against the distro's
`libhsa-runtime64.so.1.11.0`, not `/opt/rocm/lib`'s `.1.14.60204`, so
`LD_LIBRARY_PATH=/opt/rocm/lib` is needed, and without `LT_TOPO` it stops at
`hsa_iterate_agents` with no GPU agent.

Found with the 5.7.1 and 6.2.4 runs under Palare. Still open is what that hung
run was waiting on.

### ROCr's loader maps an empty buffer and fills it with its own kernel

`RegionMemory::Allocate` in 5.7.1
(`core/runtime/amd_loader_context.cpp:307-330`) allocates the code segment with
`AllocateExecutable` (`ALLOC_MEMORY_OF_GPU` with EXECUTABLE, then
`MAP_MEMORY_TO_GPU`) and a system buffer beside it, and every `SegmentCopy` goes
to the system buffer. Only `hsa_executable_freeze` moves the bytes, by
`GpuAgent::DmaCopy` dispatching the runtime's own copy kernel on its own queue,
the first doorbell of the run. ROCT also sets EXECUTABLE on the queue struct,
the EOP buffer, the context save area and the events page (`queues.c:583`,
`events.c:79`, `fmm.c` `allocate_exec_aligned_memory_gpu`), so a device parsing
an ELF at map time parses zeroes. PALARE.md says translation happens at
`MAP_MEMORY_TO_GPU`, and it can't. The device fetches the kernel descriptor at
dispatch and translates the code reachable from the entry. On 5.7.1 the copy
kernel's first `flat_load_u8` (0xDC400000 0x01000002) refused `nodecode`, since
`spec/gcn/flat.spec` had no row past gfx942.

Below KFD minor 13 the runtime registers no handler on a queue's exception
signal (`amd_aql_queue.cpp:295-310`), so a refused dispatch on an internal queue
raises no HSA error, which answers the question PALARE.md leaves open.
`hsa_executable_freeze` waits for ever and the trace is the `WAIT_EVENTS` spin,
thirty-one million lines in sixty seconds on 6.2.4.

Found running 5.7.1 and 6.2.4 under `LD_PRELOAD=libpassing.so` in WSL with
`tools/rocr.c` and `LT_TRACE=1`.

### The blit shaders sit in one table, each after its own length

`kCodeCopyAligned11` (`core/inc/amd_blit_shaders.h`) is 125 dwords, wave64, FLAT
throughout (`flat_load_u8`, `flat_store_b8`, `flat_load_b128`,
`flat_store_b128`, `flat_load_b32`, `flat_store_b32`), with `s_cbranch_vccz`,
`s_and_b64 exec, exec, vcc` and `s_mov_b64 exec, -1`. It's the thirteenth of
twenty shaders in `libhsa-runtime64.so.1.14.60204`. A four byte length precedes
each, the shader starts at the next 32-byte boundary and ends in `s_endpgm`.
From file offset 0x1be980 the lengths are 200, 192, 192, 192, 188, 188, then
456, 416, 416, 416, 412, 412, then 532, 500, 500, 500, 496, 496, then 576, 576
and 328, three families of six, newest target first. 532 is the gfx12 aligned
copy and 500 the gfx11 one, at 0x1bfb20. Reading each length as the previous
shader's fails at 532 then 500.

Found scanning for `s_endpgm` and walking the table both ways, then `llvm-mc
--mcpu=gfx1100` over 0x1bfb20, 125 instructions, no invalid encoding.
`tests/tgst.c` has the dwords. The eight bytes between a length and a padded
shader read as zero and nothing says they must.

### ROCm 7 hands the command processor a PM4 buffer first

ROCm 7.2.4 stopped at the first doorbell with a type 0 packet in the slot,
`HSA_PACKET_TYPE_VENDOR_SPECIFIC`, the `amd_aql_pm4_ib` `AqlQueue::ExecutePM4`
builds on gfx9 and later. It's a two-byte header, vendor header 1
(`AMD_AQL_FORMAT_PM4_IB`), the four dwords of a PM4 `INDIRECT_BUFFER`, a
remaining count, eight reserved dwords, and the completion signal at offset 56.
The buffer is one `ACQUIRE_MEM`, eight dwords on gfx10 and later, GCR bits set
to invalidate the code caches, size 0xFFFFFFFF with 0xFF above it for every
address (`InvalidateCodeCaches`). It's sent when a region holding code is
allocated, so every ROCm 7 program sends one before dispatching.

`spec/kfd/aqlven.spec` holds it. A wrong format refuses `kvenfmt`, an empty, too
long or unmapped buffer `kibva`, a packet past its buffer `kpm4len`, and any
opcode but `ACQUIRE_MEM` and `NOP` `kpm4op`. An invalidating `ACQUIRE_MEM` drops
every translated kernel whose descriptor is in range, and the completion signal
goes back through the dispatch tail. All of `rocr` passes on 7.2.4 through
`./latimer`, the copy kernel through the wave64 rendezvous and sixteen sums
right. `kfd26` to `kfd28` hold it.

Found in gdb on the doorbell's write index and slot, and reading
`core/runtime/amd_aql_queue.cpp`, `core/inc/amd_gpu_pm4.h` and
`core/runtime/amd_gpu_agent.cpp` at ROCR-Runtime
`e5498ba92dad7099d2027bd22bd7295ca1caf833` (rocm-7.2.4). Still open is what the
remaining count, set to 10, means to firmware.

### gfx942 is GC 9.4.3, and an MI300X's topology is enough to run a kernel

`k_kfd_device.c:348` gives `gfx_target_version` 90402 to `IP_VERSION(9, 4, 3)`
and `IP_VERSION(9, 4, 4)`, and 9.4.2 is Aldebaran at 90010, the gfx90a. So a
gfx942 node's `cu_info` comes from `amdgpu_gfx_v9_4_3.c`. Nothing from GC 11.0.0
carries across, and the old gfx1100 rows were GC 11.0.0 formulae whatever the
device was called. Node values live in `spec/kfd/node.spec` keyed by target, and
the device set is stated through LT_LAENE or `./latimer --device` (`hsa_init`
and the KFD path used to bring up a gfx942 and a gfx1100 by default), refusing
`knoset` otherwise.

With rows from an MI300X's own topology, ROCm 7.2.4 under `./latimer --device
gfx942:host` brings up a gfx942 agent, loads, freezes through the copy kernel
and dispatches, sixteen sums right. The part reports `num_xcc` 8 and a
`capability2` word of 0, which `lt_dvtp.c` didn't name. A gfx1100 code object on
it gets `HSA_STATUS_ERROR_INCOMPATIBLE_ARGUMENTS` (4109). Its location, XGMI
hive, SDMA engines, unique id and 192 GiB of VRAM are that VM's and stay the
model's, and its 626 cache entries aren't served, so `caches_count` refuses.

Found reading `k_kfd_device.c`, `k_kfd_crat.c` and `k_kfd_topology.c`, capturing
`/sys/class/kfd/kfd/topology` on the MI300X (`mi300x-gfx942` in
`spec/SOURCES.md`) and running `tools/rocr.c` on both targets. Still open are
the raw `gc_info` table, queue counts, capability words, whether
`NUM_SIMD_PER_CU` is 4 under GC 9.4.3, and whether `num_xcc` 8 against 1
matters.

### A VBIOS with no part number sends amdgpu through a null pointer

`atom_get_vbios_pn` in `drivers/gpu/drm/amd/amdgpu/atom.c` tests the wrong way
round at line 1447.

```
vbios_str = atom_find_str_in_rom(ctx, BIOS_ATOM_PREFIX, 3, 1024, 64);
if (vbios_str == NULL)
        vbios_str += sizeof(BIOS_ATOM_PREFIX) - 1;
```

A null pointer, given an eight byte head start.

`vbios_str` becomes `0x8`, every later `!= NULL` guard passes, line 1452
dereferences address 8 and the loop at 1457 walks up to forty-three bytes.
`OPTIMIZER_HIDE_VAR` keeps the compiler from folding it. It needs byte 0x2f
zero, byte 0x80 zero and no `"ATOMBIOS"` in the first 1024 bytes, which a
synthesised image has. The search covers 1024 bytes whatever the image length,
and `amdgpu_atom_parse` wants more than `check_atom_bios` does, the `"
761295520"` signature at 0x30 on every path and walks the indirect io table from
`data_table + 0x32`, starting at image offset 4 when that slot is empty.

Found reading `atom.c` at Linux `7d0a66e4bb9081d75c82ec4957c50034cb0ea449` and
building an image that meets every rule. Not run against a kernel.

### Bus mastering goes on in the interrupt block, not at probe

`amdgpu_pci_probe` calls `pci_enable_device` at line 2417 of `amdgpu_drv.c` and
leaves the command register there. The master bit is set in `ih_v6_0_irq_init`,
line 393 of `amdgpu_ih_v6_0.c`, after `IH_RB_CNTL` and before interrupts go on.
The only other `pci_set_master` calls on gfx11 are the two in
`amdgpu_pmops_runtime_resume`, back from D3. `amdgpu_discovery_set_ip_blocks`
adds common, gmc and (line 3108) psp before ih and gc, sdma, mm and mes after,
in `hw_init` order, so psp's firmware load, a device fetch, comes before the
bit.

`lt_pirq` refused MSI-X with the bit clear (`pci12`) but the ring entry still
reached host memory through `lt_dvptr`. `lt_dvbm` now records attach and master
state, `lt_pcfg` publishes it at bring-up, command register writes and reset,
and `lt_dvpa` refuses system memory with `pnomstr` for an attached function that
isn't mastering. VRAM and runs with no function attached aren't gated, which
keeps level 2 working. `pci19` holds it.

Found reading Linux at `7d0a66e4bb9081d75c82ec4957c50034cb0ea449`. Still open is
whether psp really fetches before the bit on a discrete gfx1100, or whether
`psp_v13_0` sets it by some route other than `pci_set_master`.

### Nothing on this disk explains the bit amdgpu sets for MSI

Fifty-odd gigabytes of documents on this disk and none of them says why.
`ih_v6_0_irq_init` sets `IH_RB_CNTL.RPTR_REARM` to `!!adev->irq.msi_enabled` at
line 280, live on this device (MSI-X, no INTx pin). `osssys_6_0_0_sh_mask.h`
gives bit 21 and no comment, and `ih_v6_0_irq_rearm` at line 485 is a driver
rewrite of the doorbell up to ten times under SR-IOV. Palare declares that with
the bit set the interrupt goes up again when the read pointer write leaves the
ring short, the reading that can't hang. It's declared the way
`spec/reg/model.spec` declares the rest of what this device owns. The driver
orders its own two loads with an `rmb`, and `lt_rgirq` writes the entry,
advances the write pointer and writes it back in that order (`reg07`, `pci20`).

Found reading Linux at `7d0a66e4bb9081d75c82ec4957c50034cb0ea449`. Still open is
the case where the read pointer catches the write pointer exactly, and whether
the re-raise is one message or a level.

## Tenstorrent

### Tensix cross-lane instructions gate the write, not the read

`SFPSHFT2` and `SFPTRANSP` read the neighbour's register whether or not that
lane is enabled. The IR wants a lane that's off to contribute the identity,
which means writing into lanes that are off, and `SFPCOMPC` only reaches lanes
off in the current mask and on in the saved one. So a wave reduction on the SFPU
is buildable in 21 instructions and still wrong, and the back end refuses it for
that (the register budget reason it gave earlier was wrong). The mask can't be
proved full either, since `SFPSETCC` narrows without pushing and a block
inherits the last block's LaneFlags.

Found reading the ISA documentation. The argument is in `spec/ttx/lower.spec`.

### Most of tt-llk's SFPLOADMACRO is one arm of an either/or

By `tests/tcover.sh`'s count of `TTI_SFP*` and `TT_SFP*` call sites,
SFPLOADMACRO is the biggest instruction Latimer refuses, 128 of 2536. 124 are
inside `#ifndef DISABLE_SFPLOADMACRO` or an `#ifdef`'s `#else`, whose other arm
does the same with `SFPLOAD`, `SFPMAD`, `SFP_STOCH_RND`, `SFPSHFT` and
`SFPSTORE`. The other 4 are in `init_reduce_max_min` inside
`lltt::record<lltt::NoExec>`, written to the replay buffer. SFPCONFIG has 92 of
its 119 uses in the macro arm and 27 unconditional.

```
                            uses   SFPLOADMACRO
with DISABLE_SFPLOADMACRO   1914              4
without it                  2331            128
```

tt-llk never defines `DISABLE_SFPLOADMACRO`. In tt-metal
`TT_METAL_DISABLE_SFPLOADMACRO=1` sets `rtoptions.disable_sfploadmacro` and
`jit_build/build.cpp:296` adds `-DDISABLE_SFPLOADMACRO` to every kernel, and
`.github/actions/setup-ttsim/action.yml` exports it beside `TT_METAL_SIMULATOR`
for every ttsim job, as does `scripts/run_safe_pytest.sh`. So Tenstorrent's own
simulator doesn't run SFPLOADMACRO either. I take some comfort in that.

Found with a preprocessor nesting tracker over tt-llk 36b092e8, and tt-metal
f0c969e898d. `tcover` prints both rows.

### SFPCAST mod 2 is a documented bug that's useful

The ISA documentation says that encoding was meant to convert and a hardware
fault makes it take an absolute value. It's exactly `imax(x, -x)`, `INT32_MIN`
included, so Latimer emits it for that, Blackhole only. `SFPCAST` mod 3 then mod
0 is a correct `cvt.i32.f32` except for `INT32_MIN`, which comes out `-0.0f`
instead of `-2147483648.0f`, so that's refused. I'm not proud. An absolute value
is an absolute value.

Found in the Tenstorrent ISA documentation.

### The SFPU can't take a kernel argument, and that isn't what stops it

An SFPU instruction takes operands from LRegs, immediates in its own word, and
Dst at an immediate plus device state. There's no scalar unit, no addressing
register and no path from L1 but Dst, which the unpacker fills. Only the baby
RISC-V patching an immediate before it pushes the word could bring a value in,
and Latimer emits a fixed word array. `arg` is the only refusal `ltblas` prints,
but Booth's `saxpy` refuses sixteen times on this host, four for `arg` and eight
independently.

```
gid.x  lsz.x  lid.x   no register on the SFPU, only sreg lane has one
imul                  no instruction outside SFPMUL24's 24-bit form
cmp                   nowhere to put a comparison but the lane flags
br  brc               the SFPU has no branch
cvt                   sign-magnitude -0 has no two's complement spelling
```

The other four are three `mov` and an `iadd` reading refused values. Every BLAS
kernel here opens with a bounds test, so `br` and `brc` alone stop it.

Found lowering `blas/obj/saxpy.ptx` and reading every record in `lt_wat`.

### Tenstorrent's rnd_mode field is two bits

The ISA documentation gives `RoundingMode` as 22:21 on Blackhole and a single
`StochasticRounding` bit at 21 on Wormhole. tt-llk's `ckernel_ops.h` and
`assembly.yaml` say 23:21, and Latimer's specs follow their `source` line. The
extra bits are reserved and nothing sets or reads them. Wormhole has no `VB`
field at 15:12, which the spec carries.

Found reading the ISA documentation against tt-llk.

### A Tenstorrent BAR is a rack of windows software aims

On Wormhole B0 and Blackhole A0 the low part of BAR 0 is a row of configurable
windows onto the NoC, with the array saying which tile each reaches in BAR 0
above the last of them. Wormhole has 186 in the low 496 MiB (156 of 1 MiB, 10 of
2 MiB, 20 of 16 MiB), 64 bits of configuration each. Blackhole has 210, 202 of 2
MiB in the low 404 MiB of BAR 0 and eight of 4 GiB filling a 32 GiB BAR 4, 96
bits each plus 32 bits of strided multicast configuration for the first 32. Both
arrays start at `0x1FC0_0000`, and 186 times 8 is 1488 (ending `0x1FC0_05CF`)
and 210 times 12 plus 32 times 4 is 2648 (ending `0x1FC0_0A57`), matching the
documents' ranges.

A window's configuration is `local_offset` at bit 0 and a fixed tail above.
Wormhole forms a 36-bit address in the tile, so `local_offset` is 16 bits at 1
MiB, 15 at 2 MiB and 12 at 16 MiB. Blackhole forms 64 bits, so 43 at 2 MiB and
32 at 4 GiB, and at 43 `y_start` starts at bit 61 and crosses into the second
32-bit word (`ttp18`). `spec/tt/pcie.spec` writes the tail relative to zero.

On Wormhole the kernel driver programs the inbound iATU so BAR 4 aliases the top
32 MiB of BAR 0. On Blackhole BAR 4 is its own 32 GiB of window, which is why
the p150a setup checklist puts Above 4G Decoding first. BAR 2 is the PCI Express
controller, aligned 32-bit accesses only per the Wormhole document, so
`lt_tpdec` refuses wider with `tbar2w`. Blackhole calls BAR 2 DBI and gives no
sub-map.

Found reading `tt-isa-documentation` at
`9600a914b59e03ed4a8701aa22aba145a58ead6f`. Nothing has run on a card.

### Tenstorrent's PCIe identity is readable and its interrupt isn't

Vendor `0x1e52`, device `0x401e` Wormhole, `0xb140` Blackhole, `0xfeed` a
Grendel I have no documentation for, from tt-umd's
`device/api/umd/device/pcie/pci_ids.h` and `device/cpuset_lib.hpp` (Apache-2.0).
The link is PCI Express 4.0 x16 on Wormhole and 5.0 x16 on Blackhole, LNKCAP
speed encodings 4 and 5.

Nothing here gives an MSI or MSI-X capability, vector count or table location.
Blackhole's DMA engine signals completion by writing a host physical address
programmed into `MSI_STOP_LOW_OFF_RDCH_0` and neighbours in BAR 2, and tt-umd
sets the data to zero and polls the transfer size register. So `lt_tpirq`
refuses `tnoirq`. tt-kmd would settle it and isn't on this disk.

There's no FLR. `TENSTORRENT_IOCTL_RESET_DEVICE` has link, ASIC and device
management controller resets with config saved and restored, modelled by
`lt_tplnk`, `lt_tpsav` and `lt_tpres`. There's no expansion ROM (firmware is in
SPI flash behind ARC, and the dword at `0x30` is hardwired zero), and resizable
BAR isn't stated. The class code is the one number I chose, since tt-umd matches
on vendor id alone (`cpuset_lib.cpp` with hwloc, `scripts/iommu_detect.sh` with
lspci). It's `PCIC_ACCEL` `0x12` and `PCIS_ACCEL_PROCESSING` `0x00` from
FreeBSD's `pcireg.h`, where `spec/pci/dev.spec` reads its three, and one `lspci
-n` on the p150a would settle it.

Only Blackhole's PCIe 1 tile connects directly to ARC, and a p150 wires the host
to PCIe 0, so the 2 MiB at `0x1FE0_0000` that's Wormhole's ARC window is
Reserved and the host reaches ARC over the NoC (`ttp13`). A p100 would be a
second declaration.

Found reading tt-umd and the ISA documentation.

### The NoC layout is in the diagram source, and it runs

The READMEs give totals (80 Tensix, 18 DRAM, 16 Ethernet on Wormhole, 140, 24
and 14 on Blackhole) and `NoC/Coordinates.md` gives ranges after firmware
translation. `Diagrams/Src/NoC.lua`'s `TileLabel` and `TileLabel_BH` map a raw
coordinate to its label, and agree with tt-umd's coordinate lists where both
cover a tile. `spec/tt/noc.spec` carries twelve rows a part and the generator
sums them, Wormhole to 80, 18, 16, 1, 1 and 4, Blackhole to 140, 24, 14, 2, 1,
1, 4 and 18 router-and-NIU-only coordinates, all matching first time.
`plot_unicast_path` is dimension order on the torus, NoC 0 x then y and NoC 1 y
then x, both wrapping, as `RoutingPaths.md` says in words ("travel rightwards as
necessary, turn at most once, and then travel downwards").

Found running the Lua and summing the grid.

### Blackhole's Ethernet L1 is 512 KiB in the documents and 256 in tt-umd

`BlackholeA0/EthernetTile/README.md` says 512 KiB, one of the major upgrades
over Wormhole, and `blackhole_implementation.hpp` says `ETH_L1_SIZE = 262144`,
Wormhole's number. The Tensix figures agree in both (1464 KiB, 1536 KiB), and
the model takes 512. Blackhole has no `Alignment.md`, so Wormhole's mod 4, mod
16 and mod 32 rules are enforced on Wormhole only, and Blackhole writes the DRAM
tile's `NIU_BASE` as `0x????_????_FFB2_0000`, so there's no `niu` line for it. The question marks are in the original.

Found reading the ISA documentation against tt-umd.

## ggml, llama.cpp and Ollama

### Every CUDA runtime program reaches the driver through cuGetProcAddress

Without `cuGetProcAddress`, a CUDA runtime program called one driver entry point
four times and stopped. With it, one `cudaGetDeviceCount()` resolved 376
distinct entry points in 446 calls. `tools/ltapi.c` prints the inventory, 835
entry points, 672 CUDA and 163 HSA.

Found loading the real CUDA runtime against Latimer's shim. Still open is why
cudart then stops with `cudaErrorCallRequiresNewerDriver`. The suspect is
`cuGetExportTable`, the driver's private UUID-keyed table of undocumented
function pointers, and there's no permitted source for it.

### ggml touches 57 of cudart's 460 entry points and needs every one

`cudart64_12.dll` exports 446 `cuda*` and 14 `__cuda*` names. ggml's CUDA
backend imports 57, 50 public and 7 registration, all through the PE import
directory, so every one resolves before ggml runs.

```
registration  __cudaRegisterFatBinary  __cudaRegisterFatBinaryEnd
              __cudaRegisterFunction   __cudaRegisterVar
              __cudaUnregisterFatBinary
launch        __cudaPushCallConfiguration  __cudaPopCallConfiguration
              cudaLaunchKernel  cudaLaunchKernelExC
              cudaLaunchCooperativeKernel
function      cudaFuncGetAttributes  cudaFuncSetAttribute
              cudaOccupancyMaxActiveBlocksPerMultiprocessorWithFlags
memory        cudaMalloc  cudaFree  cudaMallocHost  cudaFreeHost
              cudaHostAlloc  cudaMallocManaged  cudaHostRegister
              cudaHostUnregister  cudaHostGetDevicePointer  cudaMemGetInfo
transfer      cudaMemcpyAsync  cudaMemcpy2DAsync  cudaMemcpyPeerAsync
              cudaMemset  cudaMemsetAsync
stream        cudaStreamCreateWithFlags  cudaStreamDestroy
              cudaStreamSynchronize  cudaStreamWaitEvent
              cudaStreamBeginCapture  cudaStreamEndCapture
              cudaStreamIsCapturing
event         cudaEventCreateWithFlags  cudaEventDestroy  cudaEventRecord
              cudaEventSynchronize
graph         cudaGraphInstantiate  cudaGraphLaunch  cudaGraphExecUpdate
              cudaGraphExecDestroy  cudaGraphDestroy
device        cudaGetDevice  cudaSetDevice  cudaGetDeviceCount
              cudaGetDeviceProperties_v2  cudaDeviceGetAttribute
              cudaDeviceGetPCIBusId  cudaDeviceSynchronize
              cudaSetDeviceFlags  cudaDeviceCanAccessPeer
              cudaDeviceEnablePeerAccess
error         cudaGetLastError  cudaPeekAtLastError  cudaGetErrorString
```

46 work and 11 refuse by name, `cudaLaunchKernelExC`,
`cudaLaunchCooperativeKernel`, `cudaFuncGetAttributes`, `cudaFuncSetAttribute`,
`cudaStreamBeginCapture`, `cudaStreamEndCapture` and the five graph calls. The
two launch variants need struct layouts nothing here has probed, and a
cooperative launch needs a grid-wide barrier a host running blocks in turn can't
give. ggml calls `cudaFuncGetAttributes` to decide on programmatic dependent
launch, and its `cudaFuncAttributes` layout wants a `crtprb` probe first.
`tools/ltcrt` (`ltdemo` through the runtime) registers a hand-wrapped PTX fatbin
and a stub against `vector_add` and adds two 64-lane vectors (`c[0]=0 c[1]=1.25
c[63]=78.75`), and then `cudaGraphInstantiate` returns 801.

The same run names 12 cuBLAS and 11 driver entry points, `cuDeviceGet`,
`cuDeviceGetAttribute`, `cuGetErrorString` and the virtual memory pool
allocator.

```
cuMemAddressReserve  cuMemAddressFree  cuMemCreate   cuMemMap
cuMemUnmap           cuMemRelease      cuMemSetAccess
cuMemGetAllocationGranularity
```

ggml-cuda links the driver directly, so these don't show in a runtime trace. It
reads `VIRTUAL_ADDRESS_MANAGEMENT_SUPPORTED` (102) into `device_vmm`, and with
it zero takes its ordinary pool allocator and never calls the eight.

Found by `ltapi` over Ollama's `lib/ollama/cuda_v12/ggml-cuda.dll`, checked
against `llama.cpp/ggml/src/ggml-cuda`. `tools/crtprb` reads `cudaGetErrorName`
and `cudaGetErrorString` over 0 to 1200, pins 25 `cudaDeviceProp` offsets
against `cudaDeviceGetAttribute` and `cudaMemGetInfo` (all agree, 780 bytes
written), shows the runtime's attribute numbering is the driver's over all 135
both answer, and settles `cudaMemcpyKind` by which of five directions each value
accepts. Journals `obj/crt/err.jrnl`, `obj/crt/prop.jrnl` and
`obj/crt/fatbin.jrnl`.

### The fatbin container

`.nv_fatb` in ggml-cuda.dll holds 336 MB in 143 wrappers, one per translation
unit, and `.nvFatBi` the 143 structs `__cudaRegisterFatBinary` gets, 24 bytes,
`{magic 0x466243b1, version 1, data, filename}`, filename always null. The
container is a 16 byte header with magic `0xba55ed50` then a flat list of
entries, kind 1 PTX and kind 2 cubin. An entry header is 64 bytes for a cubin
and 80 for PTX, kind at 0, header size at 4, padded payload size at 8, payload
size at 16, PTX minor and major at 24 and 26, `sm_` at 28, flags at 40 and
decompressed size at 56. The first wrapper holds 12 PTX and 8 cubin at PTX 8.7
from sm_50 up.

Flag bit `0x8000` is a zstd frame, `0x2000` an LZ4 block, neither is stored.

| first four | scheme | entries |
|---|---|---|
| `28 b5 2f fd` | zstd | 5558 |
| `a2 7f 45 4c` and friends | LZ4 | 2228 |
| `7f 45 4c 46` | stored | 372 |

Over 1045 wrappers and 8158 entries in seven binaries from three producers the
flag matched the magic every time. `cublas64_12.dll` has 1219 LZ4 and 583 zstd.
Older builds are LZ4, CUDA 13 builds zstd, CUDA 12's cuBLAS both. Stored entries
state `dsize` and `csize` 0 (`nvoptix.dll` is 372 stored ELF64 in a row). zstd
content sizes match `dsize` (entry 0 of the first wrapper 10035 to 99960, entry
5 10085 to 35144), entry 0 is `.version 8.7`, `.target sm_50` with CRLF and a
trailing NUL, and entry 5 an ELF64. All 7756 LZ4 payloads over four binaries end
in a literals only sequence and are zero between compressed and padded size.

Found with `ltapi` and `tools/fatprb`.

### Two places RFC 8878 isn't enough to write a zstd decoder

`src/dev/api/lt_zstd.c` is RFC 8878, `src/dev/api/lt_lz4.c` the LZ4 block
format, and `lt_fdec` picks on the flag. 8158 of 8158 entries decompress to the
stated length, covering raw, RLE and compressed blocks, raw, RLE, Huffman and
treeless literals, one and four streams, and all four modes for each sequence
table.

The FSE compressed Huffman weights loop (4.2.1.2) reads at least three ways. The
reference decoder's works. Decode from state 1, and if that update ran past the
start of the stream take one more symbol from state 2 without updating and stop,
otherwise decode from state 2 and the same the other way round. Overflow is
strictly past the end. Getting it wrong gives a weight sum that won't complete
to a power of two. Table 18's rows eight and nine disagree with each other and
with 3.1.1.5, and the prose is right. `offset_value` 3 with a zero literals
length is `Repeated_Offset1 - 1` and shifts all three, row eight is that
labelled 1, and row nine needs a third offset the row above didn't produce.

The tables are 139 KB of fixed pools (512 entry literal and match length tables,
256 entry offset, 64 entry weights, 2048 entry Huffman, a 128 KB literals
buffer), and a payload too big for the caller refuses `zroom`. The largest is
16705344 bytes, in `cublasLt64_13.dll`.

Found against libzstd through Python 3.14's `compression.zstd`, the whole corpus
and generated inputs at four levels. `tests/tzst.c` keeps a frame through the
FSE and four stream Huffman paths, every prefix and strided flipped bytes, 12
tests.

### What loading all of ggml costs

At first 842 of 2959 PTX modules parsed, 0 of 5199 cubins loaded, 390 of 2111
kernels lowered and 46 of 1045 wrappers gave one (ggml-cuda.dll alone 446 of
1716, 236 of 1247, 11 of 143). The cubins hit `toosect` 1432 times (149 against
128), `badtgt` 3764 (sm_50 to sm_121 asked for sm_89) and `toosym` three (2115
against 2048), and PTX was `badsyn` 350 and `norule` 890.

`lt_sect_t` and `lt_sym_t` held a 160 byte name inline and hold an offset now
(216 to 56 bytes, 184 to 32), `LT_MAX_SECT` 128 to 4096 and `LT_MAX_SYM` 2048 to
4096 (the widest cubin in Ollama's four DLLs has 3007 sections), `lt_img_t`
535608 to 491576 bytes, `lt_dev.o` 7883264 bytes less static and `lt_hsa.o`
634880. 573 of the sm_89 symbols are over 160 characters and 30 share their
first 159 with another, so those kernels couldn't be found. `lt_snam` and
`lt_ynam` return the name out of the image, and a string table with no final
null is `strtab`. `LT_MAX_SPRM` 32 to 64, matching `LT_MAX_KPRM`. `LT_MAX_DMOD`
4 to 256 with text in one arena block, up to 32 MB a module (ggml has a 14657536
byte PTX module), 256 fatbins against 8 and 2048 stubs against 64, for 3.7 MB of
static (139 KB decoder, 2.86 MB slots, 683 KB registration). `cuModuleLoadData`
gets no length and holds itself to 2 MB, and `lt_dmrsv` takes the larger ceiling
because it's told (`rob14`). Architecture selection stays in `lt_fat.c` and
`lt_dmfat` tries the cubin and falls back to PTX. `LT_MAX_DKERN` is 256, `krns`
7802880 to 78336 bytes, and the heap is `LT_DEF_DHEAP` 192 MB with
`LT_MAX_DHEAP` 1 GB.

Now 139 of ggml-cuda.dll's 143 wrappers load and the other 4 have no entry
point, all resident in 183696929 bytes. 36 of their 6714 kernels lowered then,
stopping on `nodecode` 18044 times (0x9AB first), `norule` 8198, `indcall` 3416
and `nomod` 3212. Over all four DLLs it's 708 of 3567 one at a time and 578
together. cuBLAS adds `fnoent` 5524 (nothing at or below sm_89) and `badtgt`
22908. `prmfull` is 84 kernels against `LT_MAX_PPARM` 32, which would cost 8 MB
to raise.

Closing the stride and the packed halves moved 1237315 instructions from refused
to lowered and put `blkfull` at 1012110 and `valfull` at 342485, both at 16384
(`LT_MAX_BINS`, `LT_MAX_BVAL`), with 659533 `noslot` behind them. Over the
`fatx` pile it was 1015828 and 341423. At 65536, 4709142 of ggml's 5485432
instructions lower instead of 3675327, `blkfull` falls to 10574 and `noslot` to
42247. The ranking under that is `nomod hi` 140823, `norule hmma` 85512, `norule
ldsm` 76092 and `norule prmt` 75292. `lt_blk_t` is 684064 bytes at 16384 and
about 2.7 MB at 65536, so `src/dev/api/lt_dev.c` no longer holds one per kernel
and the block is one carve (`blkof` names its kernel the way `imgof` does for
modules), and with a 1 GB heap, 139 wrappers and 55 kernels that's 240549072
bytes on master, 202925552 at 16384 and 218654192 at 65536, one 2650144 byte
block, flat over three load and unload cycles. That's the property `pmodarn`
established for the module table. `LT_MAX_VMAP` stays 16384 (the widest kernel
has 297 names), `lt_bdef`'s 8 KB bitmap is in BSS (a function has 4096 bytes of
stack), and the SASS host's 16-bit instruction index (sentinel 0xFFFF) refuses
past `LT_NV_NOIX` with `tooidx`.

Found with `make scan`, `make pscan` and `tools/fatx.c`, which writes the cubin
`lt_fpick` picks out of each wrapper (`make fatx scan && ./fatx obj/ggml89 &&
./scan obj/ggml89/*.cubin`, `LT_GGML` naming the DLL). Still open is the next
wall, a translated kernel costing 1512160 bytes of heap, all host module, with a
1 MB code buffer carried whole.

### llama.cpp sees the runtime and the driver as one device

`cudart64_12.dll` and `nvcuda.dll` were two full builds with their own `ready`
flag, arena and tables, and ggml inits through one and calls the other, so
`cuDeviceGet` on nvcuda got `NOT_INITIALIZED` because its `cuInit` never ran.
nvcuda.dll exports both APIs now and cudart64_12.dll is a `.def` forwarder
(`name = nvcuda.name`), the way the real runtime thunks into the real driver,
and the attestation log shows one `shim latimer` block. The Linux pair are still
two objects.

ggml asks for `VIRTUAL_ADDRESS_MANAGEMENT_SUPPORTED` (102) and
`COOPERATIVE_LAUNCH` (95), both zero here. A 490 MB model didn't fit the 192 MB
slab `cuMemGetInfo` reported free, since `llama-server` never calls `lt_dheap`,
and every fatbin re-registers the same constants and kernels, so `LT_MAX_CVAR`
(512) and `LT_MAX_CFN` (2048) overflowed by about six thousand and by thousands
and `cfull` flooded the why-ring. The shim build (`LT_SHIM`) takes a 1.5 GB heap
and larger tables, and the small code model's largest static array is just under
2 GB. ggml's stream is `cudaStreamPerThread` (`0x2`), so `0x1` and `0x2` are
Latimer's one stream.

Every weight uploads, and the first kernel, `rms_norm_f32<256, true, false>`,
refuses at the SASS `shfl` at guest offset 0xa60 with `nosource`. `CUDA_CHECK`
aborts, so a run only shows the first kernel.

Found with a live `llama-server` on the CUDA backend.

### A ggml kernel runs on the card and on x86 and they agree bit for bit

Booth at `ef30796` compiled 41 of the 67 files in `ggml/src/ggml-cuda` to 170
`.entry` points, and 167 lowered, the other three refusing on `trap`. Softmax,
RoPE, norm and the quantised dot products stopped in Booth at E173, E073 and
E105. `conv_transpose_1d_kernel` (a multiply-accumulate with stride, padding,
dilation and three ways to skip a tap) holds `blas07`'s bound on both hosts, `nu
= (K+4) * 2^-24` with K the trip count, worst relative error 1.02e-07 against
1.13e-06, and its 136 outputs are identical on the card and x86.

Found by `gst29` to `gst32` over Booth's unedited `tests/kernels/ggml_ct1d.ptx`, three
blocks of 64 with 56 lanes exiting early. Still open is whether `div.s32` and
`rem.s32` agree at negative dividends.

## Running one vendor's kernel on another's card

### A CDNA kernel runs on an Ada card

`tests/kernels/tri_vadd.hsaco`, `tests/kernels/tri_vadd_942.hsaco` and `tests/kernels/mtx_vadd.hsaco`
(gfx1100, gfx942, gfx1100, all wave64 by their descriptors) translate and run on
the 4060 Ti, sixteen elements right. `width()` in `src/be/nv/lt_nvbe.c` is only
reached from `sreg lane`, the six reductions and the cross-lane family, so
wave64 costs nothing until a lane looks at another.

Found via `lt_xlate`, `lt_nemit` and `lt_nvcub`, launched through `nvcuda.dll`
at grid 2 by 8 lanes, `gst10` for the gfx1100 file. Driver 12.6.

### A wave of sixty-four runs on a warp of thirty-two

Wave `k` of the CTA is threads `[64k, 64k+64)`, two warps, and every cross-lane
operation exchanges through shared memory behind a named barrier those two
share. The index is `tid >> 6` in a register, uniform across a warp. `sreg lane`
is the linear thread id modulo 64 (not `SR_LANEID`), built from `SR_TID.X`,
`SR_TID.Y`, `SR_TID.Z` and the block dimensions in the constant bank. A
1024-thread CTA at wave64 is sixteen waves and there are sixteen barriers, so a
block with its own `bar` starts the wave barriers at 1 and `lt_nvk_t.mthr` is
960. `lanesk` refuses a cross-lane operation in a span the wave doesn't agree
on, and `wavequit` refuses a lane leaving by `exit` or `ret` in a divergent
span, which would hang the wave. The copy kernel idiom emits at wave64 in 47
dwords, 32 registers, 8192 bytes of shared scratch and two barriers.

Found by `nvs10` (all thirty cross-lane operations at wave 64, forty rounds of
sixty-four lanes against x86) and `gst15` over gfx942 `tests/kernels/w64_lane.s`, which
reads lane 40 with `v_readlane_b32` and all of VCC with `s_cbranch_vccz` (61 IR
operations, 133 dwords, 38 registers, all lanes right). RTX 4060 Ti, driver
12.6. Still open is one thread holding two lanes (ten predicate registers
against the part's seven) and `bar.red`, a barrier plus `vall` or `vany` in one.

### ROCm's own copy kernel runs on the NVIDIA card

`kCodeCopyAligned11` lowers to 484 Lingua operations and emits as 808 dwords of
SASS with 8192 bytes of shared scratch, and copies a buffer through all four
phases (byte head, b128 body, b32 body, byte tail), every covered byte right and
nothing past them touched. The tail runs 40 of 64 lanes under a real `s_and_b64
exec, exec, vcc`. That took `brcu` (a GCN `brc` is wave-uniform and a PTX `@p
bra` isn't, and a ballot under a uniform branch is what `VOTE` answers),
`andexec` without a push, and the restore below. On x86, which runs a lane to
the end before the next, the fold in a divergent loop refuses `lanediv`,
correctly.

With a head that isn't a multiple of the wave the run doesn't come back. The
head's exit test is re-evaluated after the body narrows EXEC, the second fold
reaches only lanes that are on, and the wave splits at a `brcu` that says all
lanes agree. VCCZ is one bit over all of VCC that nothing gates, and the IR's
nearest word is a fold, per lane and gated.

Found by `gst16` and `gst17`, 1384 bytes with a head of 64 and a tail of 40, and
a head of 32 that doesn't return in ten seconds. Dwords from
`libhsa-runtime64.so.1.14.60204`. RTX 4060 Ti, driver 12.6. Still open is the
cost of `brcu` folding over the lanes that are on, a rendezvous on every uniform
branch at wave 64.

### A restore from a saved mask is three cases

`s_mov_b64 exec, s[4:5]` used to lower to `popexec` regardless. With a push live
the stack holds the mask and `popexec` is right (LLVM's guarded kernel). With
none, `allexec` then `andexec` on the register is right if it holds a mask
written with the wave whole, which the front end tracks with a bit per scalar
register, cleared by any other write and at a label. Anything else refuses
`maskgap`. One counter had done for the push depth and the narrowing chain `%m`
reads, so after `s_mov_b64 exec, -1` the next `s_and_b64 exec, exec, vcc` folded
a dead mask in, twice in the copy kernel. They're two counters now.

Found by `gcn65` to `gcn69` over llvm-mc encodings at gfx1100. Still open is
`s_or_b64 exec, exec, sN`.

### A 64-bit value slot written at two widths narrowed a shift

`wide()` in `src/be/nv/lt_nvbe.c` read a value's width off its last definition.
`v_mbcnt_lo_u32_b32` and `v_mbcnt_hi_u32_b32` build a mask at u64 and count it
at u32 in one temporary, so lane 40 built `(1 << 8) - 1` instead of `(1 << 40) -
1` with a 32-bit `SHF` and counted eight bits where x86 counted thirty-two. A
slot is wide if any definition is, and the twenty-three lowerings emit their own
type (`lt_idty`). The 64-bit subtract is `dsub`, the 64-bit negation of the
right side added on, seven instructions, the carry into the high half being one
exactly when the low half is zero, and `ineg` is that with zero on the left.

Found running `v_mbcnt_lo_u32_b32` in a gfx942 kernel at 64 threads against
`lt_xrun`, and `nvs01` (`isub.i64`, `isub.u64`, `ineg.i64`, 40 rounds of 64
lanes against x86). Still open is the `IADD3` negate under `.X`, which would
make it two instructions.

### A 128-bit access is two 64-bit ones

Every 128-bit thing on every guest here is an access (SASS `ty` 6, AMD `dwordx4`
or `b128`, PTX `.v4.b32`) and none has 128-bit arithmetic. So the six SASS
instructions carrying `ty` and the four `global` forms lower as two 64-bit
accesses eight apart, as `s_load_dwordx4` and the two `flat` forms already did.
Every host's widest `lt_itbits` branch is 64 bits (159 such questions over seven
hosts), so a 128-bit type would have truncated quietly. x86 falls through to a
rexw `mov` and z picks `LG`.

Found with `tools/vchk.ptx`, a `.v4.f32` load and a store of four hostile
constants, one `ldg` and one `stg` at ty 6. `nvdump` and `xdump` wrote the same
28 bytes, `18110a03 342d261f 5049423b 6c655e57` loaded and `7fc00001 7f800001
80000000 00000001` stored. RTX 4060 Ti, sm89, driver 12.6. `make scan` went 4782
to 4786. `src/be/sfpu` refuses any load on `notype`, and `s_load_dwordx8`,
`s_load_dwordx16` and `uldc` at ty 6 refuse `wide128`. The other six hosts take
both widths, as `tests/mtx.want` has said since the b64 rows went in.

### A tiled sgemm built for CDNA3, RDNA3 and RDNA4 runs on the 4060 Ti

`tests/kernels/tile_sgemm.cl` is a 64x64x64 single precision multiply, 16 by 16 tiles
through 2048 bytes of LDS, a barrier either side, 256 work items a group on a 4
by 4 grid.

```
target    wave   IR ops   values   notes
gfx942      64      287      220   8256 byte cubin
gfx1100     32      319      204
gfx1200     32      327            two bar for two signal and wait pairs
```

All hold `blas07`'s bound (`gam * mag`, `nu = (K + 4) * 2^-24`, 4.05e-06 at K =
64) with worst relative error 7.68e-08, and all 4096 floats match x86 exactly.
It also lowers at gfx900, gfx90a and gfx1030, and all eight targets now.
`blas12`'s plain sgemm (`tests/kernels/tri_sgemm.ptx`, a thread a row, a block-y a
column) had only ever been emitted (`lt_xemit`, `lt_semit`, `lt_remit`,
`lt_aemit`, `lt_kemit` and `lt_nemit`), and it runs in 109 operations and a 4848
byte cubin, worst error 1.02e-07. That PTX moved out of a string in
`tests/tblas.c`, and it isn't `sgemm.ptx` because `tests/layers.sh` would read
`src/blas/lt_cbl.c` naming the routine `sgemm` as the library naming a test.

The builds are `tests/kernels/tile_sgemm_942.hsaco`, `tests/kernels/tile_sgemm_1100.hsaco` and
`tests/kernels/tile_sgemm_1200.hsaco`. Found by `gst13` to `gst23`, built with LLVM
18.1.8 (`C:/LLVM/bin/clang.exe`, `--target=amdgcn-amd-amdhsa -mcpu=gfx942` and
so on) and `tools/gcorpus.sh`'s OpenCL options. RTX 4060 Ti, sm89, driver 12.6.

### The AMD host's allocator puts the sgemm in 62 registers

The AMD host (`lt_amd.c`) used to give each value the next VGPR, and the sgemm's
207 values wanted 306 and refused with a bare `LT_EFULL`, which says `nohreg`
with the count and limit now. A live range is an interval over the block widened
over loops (at most 64 back edges, innermost first, guarded fixpoint). The sgemm
takes 62 at gfx942 and gfx1100 with no spills and the copy kernel (484
operations, 354 values, wanting 588) takes 42. Spills go by divergence, carried
over from Booth's `ra_ssa`. A uniform value goes to an SGPR above the mask block
(one `v_readfirstlane_b32` out, one `v_mov_b32` back), a divergent one to
per-lane scratch through the private aperture in seven instructions. 250 live
values spill 31, all scalar. 300 spill 131, 48 scalar until the pool ends at s95
and 83 to scratch. 900 refuse `nohreg`, the spill area being 512 slots.

Found lowering `tests/kernels/tile_sgemm_942.hsaco` and the copy kernel. Every byte
disassembles at both targets (2205 and 2025 instructions for 300 uniform values,
3096 and 2842 divergent), `make assay` agrees 250 of 250 and 251 of 251, and
`amd26` runs a gfx942 block back through the GCN front end on x86 (125 values in
54 registers, back as 217 operations). On that trip `buffer_wbl2`, `buffer_inv`,
`buffer_invl2`, `buffer_gl0_inv` and `buffer_gl1_inv` lower to `fence`, and the
sgemm stops on `s_andn2_b64` writing EXEC (this host's parking idiom) and on
`exit` as `s_mov_b64 exec, 0`. Spills don't survive it, since
`v_readfirstlane_b32` has no word for the first active lane and `s_mov_b64` of
`src_private_base` gives `noslot`. Still open is all of it on silicon, and
whether `scratch_load_dword` with SADDR off would be a better divergent spill.

### Qwen says Wellington on an MI300X

Ollama's NVIDIA build asked "The capital of New Zealand is" and got
"Wellington." back from an AMD card. The kernels are ggml's, compiled to PTX by
Booth, lowered by Latimer and emitted as gfx942, and as far as Ollama can tell
it's talking to `CUDA0`, compute 8.9, described as "Latimer Virtual Wave".
`llama-completion` gets its answer at a full prompt batch as well, 21 kernels
translated and all of them run on the card. Qwen2.5-0.5B, q8_0.

It needed a way for a wave to say it had trapped (it writes its line into a
kernarg word, `lt_adrun` reads that back as `astop`, why 403) and it needed
`frag`. An NVIDIA matrix fragment comes out as `v_mfma_f32_16x16x16_f16`, the
lanes shuffled between the two layouts from `spec/ir/frag.spec`, and since a
warp is 32 lanes and the wave is 64 the whole thing runs twice, once a
sub-wave. About 1100 instructions a fragment, which nobody is proud of.

Fusion has to be off (`GGML_CUDA_DISABLE_FUSION=1`). With two warps sharing a
wave the fused kernel gets a different number from the host engine, and with
one warp they agree.

Found 2026-09-25 on an MI300X. `gst57` emits the two MFMAs at gfx942 and
`gst58` has gfx1100 refuse by name, having no fragment of its own.

If you read my little post, no, it never said up the Wahs. But big ups anyways.

## The CPU hosts

### The disp8 scale for a broadcast fp16 element is in volume 1

Of course it's in volume 1. An EVEX disp8 is that byte times a factor N set by the tuple type, and a wrong N
still assembles and reads somewhere else. SDM 2.7.5's table 2-34 covers the
tuple types broadcast reaches (Full and Half) and table 2-35 the rest. Table
2-34's four Full rows are a dword input with W nought and a qword with W one,
broadcast off and on, and the prose says EVEX.b is for dword or qword elements.
VADDPH's page says Full, it broadcasts sixteen bits, and `vaddph
32(%rax){1to32}, %zmm2, %zmm1` assembles with a disp8 of sixteen, so N is two
where the table says four. Volume 1, 15.6.5, has the principle the table
instances. For an instruction that updates one destination element or fetches
its source element individually, the compressible low address bits are the
element's width in bytes. So `spec/x86/evex.spec` has `full16` and `half16`
beside `full` and `half`, and splits Tuple1 Scalar into three and Tuple1 Fixed
into two, since the SDM picks those rows by an input size the encoding doesn't
carry.

The combined volumes' list of tables calls them 2-32 and 2-33 on page 2-40,
which prints them as 2-34 and 2-35, and the front matter runs two behind from
2-28 on, so `spec/x86/evex.spec` and `src/be/x86/lt_evex.c` cite sections.

Found in the June 2024 combined manual, with llvm-mc 18.1.8 agreeing with volume
1.

### 94436 x86 encodings agree with llvm-mc

`tests/assay/x86e.sh` has the encoder state the instruction and the bytes, hands
llvm-mc the instruction, and wants the bytes back. 94436 rows over 56 forms
cover all eighteen tuple types, all thirty-two vector registers in reg, vvvv and
rm, all eight mask registers with and without zeroing, all four static
roundings, broadcast at all three lengths, every base and index register
including the two that mean something else in a SIB byte, all four scales, and
thirty-eight displacements straddling every disp8 times N boundary, in two
seconds. It found the no-index and no-vvvv sentinels both being thirty-two,
which refused every vvvv instruction with no index and would have put the wrong
V' on an upper sixteen second source, and that llvm-mc writes nought in a SIB
scale with no index, which is ignored.

`tests/assay/x86.sh` covers the scalar emitter, which writes disp32 for patched
frame slots and relocations for branches, so its 3018 bytes can't come back the
same. It checks that llvm-mc decodes every byte without a warning and that the
eighty places `x86.want` names hold the right instruction and operands, in Intel
syntax. That's a golden file.

Found by `make assay`, llvm-mc 18.1.8.

### EVEX runs on this desk

The desk is a Ryzen 5 7600X, Zen 4 with AVX-512. `tests/tevx.c` builds with
`lt_evenc` into an executable page, calls it and reads back, ten tests. Masks in
aaa keep unnamed lanes and with z zero them, the upper sixteen registers work
(R', X and V' all right), and a vaddps against 64(%rax) with disp8 sixteen and N
four reads the float at byte sixty-four. One plus three times ten to the minus
eight is one under round-to-nearest and round-down and the next float up under
round-up, so L'L is the rounding mode on the machine. Without AVX-512 `lt_xrun`
refuses at `LT_W_NOHOSTX` (`lt_evhas` is the CPUID check, `x->nevex` the count),
which now names the four extensions the back end already needed. Nothing lowers
to EVEX yet.

Found by `make test`, family `evx`, on a Ryzen 5 7600X.

### RISC-V was converting an unsigned 64-bit integer as signed

`cvtsi2sd` is signed, so x86 refused u64 to float (`notype u64`, 1028 of the
3197 lowered ggml kernels). With the top bit set x86 now shifts right by one,
ORs the dropped bit back, converts and doubles, exact since everything below the
rounding point is sticky above 2^62. `x8648` holds 12345, 2^63+1 to 2^63, all
ones to 2^64 in f64 and 0xFFFFFFFFFFFFF800 to 2^64 in f32. RISC-V passed rs2 2
(FCVT.S.L, FCVT.D.L) for every 64-bit source, so values at or above 2^63 came
out negative. 21.5 of the unprivileged ISA gives rs2 3 for unsigned. aarch64
already used UCVTF.

Found with `xstat`. x86 emits 1961 of the 3197, up from 933, and `lanediv` 1136,
`toobar` 58 and `dblrnd` 40 are left. The RISC-V fix hasn't run on an RV64 host.

### BCR 14,0 only serialises with fast-BCR-serialization

`BCR 14,0` is `src/be/z`'s only fence, and it serialises only with the
fast-BCR-serialization facility, STFLE bit 45, which also carries
population-count and high-word, both already required. The line cites it now.

Found reading SA22-7832-14.

## Memory models

### AMD's ISA documents and LLVM disagree about a wave's own stores

CDNA3 and RDNA2 state no ordering rules or scopes and never say acquire or
release, and RDNA4 4.1.1 is the first that does. LLVM's `AMDGPUUsage.rst` states
scopes and per-generation sequences, and they disagree in five places.

LLVM emits nothing for wavefront scope acquire, release, or monotonic load or
store, taking a wave's accesses as ordered. CDNA3 4.4 agrees for vector memory
(issue order, reads and writes mixed). RDNA2 4.4 says a wave's stores aren't
kept in order with each other. RDNA4 5.7.1 narrows that to different addresses
and keeps a store then a load to one address in order. So intra-wave message
passing with a wavefront release relies, on RDNA2, on something RDNA2 denies.

- LLVM justifies `buffer_gl1_inv` by an L1 shared across a shader array's WGPs,
  and RDNA2 only says read-only L1 caches, that stores and atomics bypass L1,
  and that it's coherent.
- RDNA4 Table 16 gives writeback and invalidate columns for the CU cache and L2
  only, so it doesn't say what `global_inv scope:SCOPE_SE`, which LLVM emits in
  WGP mode, does to the shader engine cache.
- None says agent scope. CDNA3 has wave, group, device and system, RDNA2
  nothing, RDNA4 CU, SE, DEV and SYS, with CU coherent within a work-group and
  not a WGP.
- CDNA3 atomics have two scopes, since SC0 is the return flag, so a work-group
  scope atomic can't be encoded, and LLVM emits a bare atomic for work-group and
  agent alike.

Found reading `AMDGPUUsage.rst` at `b72f1f9` against the CDNA3, RDNA2 and RDNA4
PDFs. `spec/mm/gcn.model` transcribes LLVM and names where it declined. None of
it has run on silicon, and the wave store question is the one to run first.

### The Principles of Operation never says two CPUs agree about one location

Intel says "Any two stores are seen in a consistent order by processors other
than those performing the stores" and "Writes by a single processor are observed
in the same order by all processors", which forbids IRIW and makes coherence
total in `spec/mm/x86.model`. Arm's cat file gets it from herd's coherence
generation and RVWMO's Coherence axiom is `acyclic co|rf|fr|po-loc` over a total
per-location `co`. The z/Architecture Principles of Operation states every rule
per observer ("as observed by other CPUs and by channel programs"), 5-137's
three sentences in "Relation between Operand Accesses" settle program order
pairs per observer, 5-120's "Sequence of Storage References" sets it up that
way, 5-121 says other CPUs may see a different sequence from the conceptual one,
and nothing on 5-130 to 5-139 joins the observers.

So `spec/mm/zarch.model` leaves two CPUs' writes to one location unordered, and
`corace` and `cochain` come out of the lowering check outside both guest models,
nine placements. `corace` is two threads each writing a location and reading it
back, both seeing the other's value. Adding the totality axiom removes all nine
and nothing else. Chapter 3's one shared main storage and 5-132's results being
placed in it can be read as giving the order, and that's a reading.

Found reading SA22-7832-14 against `spec/mm/gcn.model` and `spec/mm/ptx.model`
with `gen/ltherd.ml`, `tests/tmm.c` mm24 holding the nine rows. Still open is
whether a z machine has done it (z390 runs one CPU). One sentence from IBM on
whether two CPUs' stores to one location take an order they both see would
settle the document, and it belongs on 5-137. It's a big book to be one sentence
short.

### x86, aarch64 and RISC-V admit nothing their guest forbids

`gen/ltherd.ml` rewrites each litmus test through `spec/mm/<host>.lower` into
the fences and accesses the back end emits, enumerates the host model's
executions and holds them against the guest model's, 324 rows by guest, host,
test and placement. x86, aarch64 and RISC-V are clean. That's fifteen programs.
Every program would need a proof over the mapping, the compilation scheme
argument Batty, Memarian, Owens, Sarkar and Sewell make for C11 to x86 and
Power, a theorem per host.

Every test has two threads, which can't separate multiple-copy atomicity. IRIW
needs four and WRC three, and `gen/ltherd.ml` takes them, but `lt_mkrn` refuses
above two at `LT_W_TOOTHRD` (`mm13`). A read-modify-write is one event, exact
for RVWMO AMOs and x86 locked instructions, but `src/be/sve` emits LDXR and STXR
and `src/be/z` a compare-and-swap loop, so both carry `refuse rmw`. A `.lower`
file is a reading of its back end (`spec/mm/x86.lower` of `facc` and `mfen` in
`lt_x86.c`). `src/be/sve` uses LDR then DMB ISHLD for acquire and DMB ISH then
STR for release where LDAR and STLR would do, the instructions four of the ten
arms of Arm's barrier-ordered-before exist for. The model says the barriers are
sound and two aren't needed. x86 and z give acquire and release for nothing, and
the RISC-V base ISA has no load-acquire or store-release.

Found by `gen/ltherd.ml` over `spec/mm`, `make gen` and `tests/tmm.c` mm19 to
mm24. Nothing was measured.

## Benchmarks and what things cost

### The CPU noise floor

`make benchmark` first runs a build against itself. The clock is
`QueryPerformanceCounter` with `QueryPerformanceFrequency` on Windows and
`clock_gettime(CLOCK_MONOTONIC)` elsewhere, tick 100.0 ns (smallest change in
sixty-four tries), and under ten ticks refuses. On a Ryzen 5 7600X desktop under
Windows 11 with other things open:

```
quantity                          size        round-to-round IQR
front.ptx, front.sass, emit    5 to 8 ms       3% to 13%
total, one pass over 323 kernels  21 ms        3% to 11%
front.gcn, lower.gcn        400 to 600 us     15% to 33%
decode.gcn                       150 us       15% to 45%
```

Five invocations gave `total` medians of 20.622, 21.226, 21.418, 21.607 and
22.065 ms, 6.7 per cent. Identical builds in one invocation differed by up to
8.5 per cent at milliseconds and 26.6 at 200 microseconds, so under about ten
per cent or about thirty respectively is noise. A difference has to clear the
wider IQR and the middle eight tenths of paired differences have to agree on
sign. Rounds go A B B A, since A B A B called the second build faster every time
(three false positives against none). The second build was always faster, which
is how you know it wasn't.

Twelve `make test` runs took 41.0, 41.9, 42.8, 43.4, 43.5, 44.8, 44.8, 45.6,
45.8, 55.2, 57.1 and 57.9 seconds, medians 2.3 per cent apart against IQRs of
2.1 and 11.6, so a budget needs medians of six. `layers.sh` and `rules.sh` took
13.6, 14.3, 14.4 and 14.7, and the runner 22.4, 29.2, 31.0, 34.3 and 36.6 in
order on one binary, its 1190 process spawns drifting up over the afternoon.
Scaling by block count wrote a megabyte past a half megabyte buffer at sixteen
thousand blocks of sixty-four, so the harness repeats a fixed launch and a
kernel whose digests disagree is unmeasured.

Found by `make benchmark` over `obj/corpus` and `tests/`.

### The GPU noise floor

`make benchmark BENCH=-g` pits the original against Latimer's on one card, after
two hundred warm-up launches (one dispatch on Vulkan). An interval is four
launches of 65536 groups, 2,097,152 invocations, A B B A. CUDA uses
`cuEventRecord` and Vulkan is wall clock round the submit.

```
arm                                     B - A            round-to-round
the original cubin against itself       0.00% all 18     0.00% to 0.45%
SPIR-V on the 4060 Ti against itself   -0.40% to +0.69%  0.51% to 26.5%
SPIR-V on the Radeon against itself    -3.00% to +11.4%  2.75% to 92.9%
```

CUDA's floor is about half a per cent, repeating to a hundredth over three
invocations. Vulkan's is about one per cent, thirty for four kernels. The
Radeon's is several per cent on large kernels and useless on small, because
`lt_vkrun` copies every buffer both ways each dispatch, 1.8 ms at 96 KiB and 0.2
ms at 8 KiB.

Found on an RTX 4060 Ti and the Radeon iGPU of a Ryzen 5 7600X under Windows 11.

### Latimer's registers against NVIDIA's compiler

`cuFuncGetAttribute` attribute 4 gives exactly what the nv allocator wrote to
`sh_info` for 111 of 111 cubins. AMD's original VGPRs come from
`compute_pgm_rsrc1` at a granule of eight.

```
quantity             n   original  before  after  before  after  over 42
nv registers       111       9       34      18   3.17x  1.76x   10 -> 3
gfx1100 VGPRs        5      24       46      44   1.88x  1.71x
nv code bytes      116     512     2016    2016   5.29x  5.29x
gfx1100 code bytes   5     484     2852           5.32x
```

The median deltas before were +25 nv registers, +1504 nv bytes, +22 VGPRs and
+2368 gfx1100 bytes. Emitted counts ran 22 to 62 against 4 to 36. 65536
registers and 1536 threads put the occupancy cliff at 42, and 62 caps it at 1057
threads. The median kernel is 32 guest instructions, 96.5 IR operations (3.09
each), 71.5 values (2.34), 15.5 live with 64-bit as two, and 35 registers
against 9. 16 were a reserved block (R0 to R3 and six pairs R4 to R15, eight
VGPRs on AMD), about six and a half the IR's extra live values, three and a half
allocator slack. The peak is 15.5 with loops widened or not, two kernels aside.
`LT_OPT=+regpack` (level two, off by default) puts scratch above the values and
counts only what's reached. 110 of 111 still use more than the original. Three
`gp_kern` at 44 to 46 and a `tsgemm` at 60 are still over 42. Wall clock didn't
move (-0.86 per cent over eighteen kernels), including `question7_power_rule` 46
to 34 and `question5_hyperbolic` 50 to 37, both transcendental chains. AMD's
scratch block is aligned even, since odd made llvm-mc normalise a field, and
values start at v1 since v0 holds the packed workitem id (only `amd26` noticed).
`spec/cfg/flags.spec` now lets a level two row carry a model line or a runners
line, never both or neither, and `ltbench`'s digest folds in the nv, gfx942 and
gfx1100 bytes.

Found by `make benchmark BENCH=-g` over `obj/corpus` and `tests/` on an RTX 4060
Ti. Still open is live range splitting for the four.

### What a basic block costs

The SPIR-V back end emits an `OpLoopMerge` loop round an `OpSwitch` on a state
variable. Padding the IR block with k empty entry blocks prices a boundary. At
32 extra blocks, per launch of 2,097,152 invocations:

```
host and part                 ns per extra basic block    as % of the kernel
SASS on the 4060 Ti           434 median                  +14.6% to +22.8%
SPIR-V on the 4060 Ti        4218 median, 2192 to 23824   +10.6% to +94.3%
SPIR-V on the Radeon iGPU  416948 median, 201139 to 993110   +135% to +4223%
```

The SASS figure is one instruction. Padding `test_lds` costs 0.441 us a launch
an instruction and a barrier's two MEMBAR.CTA 0.513 us. The SPIR-V boundary is
9.7 times SASS's on the same card. Three looping kernels show about 4800 ns in
SASS.

`spvflow` (level two) emits `OpSelectionMerge` and `OpLoopMerge` where the
segment graph nests. A back edge x to h makes h a header spanning [h, x+1), and
it needs all segments reachable, nesting loop spans, each conditional's merge
inside its loop, one stack, and every edge a fall-through, a branch to the
innermost merge, an innermost break or continue, or a return. Dead segments are
dropped. Barrier blocks keep the state machine, and cross-lane blocks too by
choice.

```
host and part                    ns per extra basic block, 14 that nest
                                 state machine          nested
SPIR-V on the 4060 Ti            4212 median            3 median, 127 worst
SPIR-V on the Radeon iGPU      216891 median           30 median, 367 worst
```

Nothing in the corpus or in 20000 generated blocks raises a refusal only dead
code would. Nested is inside the floor (0.3 per cent median, 1.6 worst).
`test_lds`, `coop_kernel` and `dce_side_effects` went 6438 and 952249 to 6409
and 951914. Of 112 SPIR-V kernels 104 nest, 7 keep the state machine for a
barrier and 1 for a cross-lane operation, and 102 needed the dead segment rule
because a cubin ends `EXIT` then `BRA` to itself.

Found by `make benchmark BENCH=-g`, plain and `LT_VKDEV=radeon`. `spirv-val`
passes 103 generated and 104 corpus modules, and `tests/optchk.sh` runs ltx,
ltrt, ltblas and a digest a block over 4000 generated blocks.

### What the fences round a barrier cost

Four of the 118 lowering corpus kernels carry a barrier. Per barrier:

```
host       bytes  what it is
nv           +32  two MEMBAR.CTA
gfx942       +40  buffer_wbl2, s_waitcnt, buffer_inv, twice over
gfx1100      +48  s_waitcnt, s_waitcnt_vscnt, buffer_gl1_inv, buffer_gl0_inv, twice
SPIR-V       +24  two OpMemoryBarrier
```

As `ordtail` predicted, AMD's `fen` is scope blind, so a work-group fence is the
system sequence, six instructions round a two-instruction barrier on gfx942 and
eight round four on gfx1100. aarch64 adds two `dmb ish`, RV64 two `fence`,
SPIR-V two `OpMemoryBarrier` beside an `OpControlBarrier` already carrying
AcquireRelease, x86 and z nothing (a barrier kernel through `ltrt` grew from
1248 to 1280 bytes of SASS and 72 bytes of bookkeeping elsewhere).

```
kernel               without    with     delta   floor
test_lds             343.0 us  347.1 us  +1.19%  0.30%
coop_kernel          293.9 us  298.0 us  +1.39%  0.35%
dce_side_effects     243.7 us  242.7 us  -0.42%  0.42%
```

Found by `make benchmark BENCH=-g` on an RTX 4060 Ti. AMD can't be timed here.

### Two kernels write a different NaN from the card

With a byte ramp fill and 65536 groups, sixteen of twenty kernels wrote the
original's bytes. `question5_hyperbolic` and `question7_power_rule` in
`mymathhomework.cubin` each differ in one word, `7FFFFFFF` from the card and
`7FC00000` from Latimer, at one group of thirty-two too. `ltrt` misses it
because it fills `0x3F800000 | k`. `obj/corpus/vector_add.cubin` and
`dce_all_live` write past the buffer at 65536 groups and are unmeasured.

Found by `make benchmark BENCH=-g` on an RTX 4060 Ti.

## Elsewhere

### SLATEC's machine constants are commented out, and it fails silently

`I1MACH`, `D1MACH` and `R1MACH` in `/c/dev/numerical/SLATEC/src/original/src`
have every platform's constants as comments and zero active `DATA` statements,
so `I1MACH(k)` is zero for every `k`. `IMACH` is never filled and `I1MACH(1)` to
`I1MACH(5)` come back zero. The range check only catches a bad index and the
array is `SAVE`d. In the Brent multiple-precision package, which makes `DQDOTA`
and `DQDOTI` a real needle, `MPBLAS` sets `MPBEXP = I1MACH(8)/2-2`, `MPB =
2**MPBEXP` and `MPT = (2*I1MACH(14)+MPBEXP-1)/MPBEXP`, which as shipped is
`MPBEXP = -2`, an integer `2**-2` of zero and one digit, and it still returns
numbers. Uncommenting the IBM PC block, sixteen `DATA` lines, gives `I1MACH(8)`
31 and `I1MACH(14)` 53, base 8192 and nine digits, 117 mantissa bits, and all 32
golden values in `tests/test_linear_dqdot.f90` reproduce, none before. Zero of
thirty-two, delivered without a word of complaint.

Found compiling `i1mach.f` unchanged against a five-line driver. Still open is
whether the distribution always shipped this way, since editing those files was
the 1980s install step.

### A private slab loses its stores across a loop on AMD's Windows driver

`vk06` has sixteen lanes store into their own local slab, cross a barrier and
read back. The NVIDIA card is right. The Radeon iGPU (vendor 0x1002, device
0x164E, Windows driver 31.0.14046.0 of March 2023, Vulkan 1.3.242, driverVersion
8388866) read zero on every lane, and a plain branch does it too, since the
emitter wraps segments in a loop round a switch. It takes an array `OpVariable`
in Function storage, no initialiser, a store and load index folding to a
constant, and store and load in different blocks across the back edge. Remove
one and it's right (an invocation-id index, a scalar variable, or the loop
unrolled).

`spirv-val` accepts it at vulkan1.2, 1.3, 1.4, spv1.5 and spv1.6. SPIRV.html
3.3.8 makes an uninitialised Function variable poison and 2.2.6 makes composite
elements independently poison, so storing and reloading element two is defined,
and the section's example loads an uninitialised Function variable without
undefined behaviour. NVIDIA's 616.256.0 and Mesa's lavapipe under WSL (llvmpipe,
LLVM 20.1.2, mesa-vulkan-drivers 25.2.8) are right. An `OpConstantNull`
initialiser (three words plus one on the variable) fixes every shape and makes
local memory start at zero, which no other host promises.

Found hand editing the disassembly, reassembling with `spirv-as` and running it
through `lt_vkrun`. Still open is which AMD compiler pass does it. WSL has no
`/dev/dri` so RADV found no device, `spirv-opt` isn't on this disk, and amdvlk
and newer Adrenalin are unknown.

### The Radeon's default subgroup isn't its only one

`gst53` returned `LT_EISA` on the Raphael iGPU (vendor 0x1002, device 0x164E)
with `lt_vk_t.last` still `VK_SUCCESS`, Latimer's own `badwidth` comparing the
block's wave of 32 against `VkPhysicalDeviceSubgroupProperties.subgroupSize` of
64. `VkPhysicalDeviceSubgroupSizeControlProperties` reports `minSubgroupSize`
32, `maxSubgroupSize` 64 and `requiredSubgroupSizeStages` compute, with
`subgroupSizeControl` offered. The 4060 Ti reports 32, 32 and every stage.
Requiring 32 on the stage, the Raphael's 256 answers match x86 bit for bit.
`supportedOperations` is 0x000000FF on the Raphael and 0x000007FF on the 4060
Ti.

`VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_SIZE_CONTROL_PROPERTIES` is
1000225000 and the features structure 1000225002, the reverse of most
neighbouring blocks, and an unknown `sType` in `pNext` is skipped silently, so
off by two reads as no size control on both vendors. A `pNext` zero needs a
non-zero seen somewhere before it's believed.

Found by `gst53` on the Raphael iGPU and the RTX 4060 Ti.

### Vulkan won't say where a cooperative matrix element lives

`VK_KHR_cooperative_matrix` gives `OpCooperativeMatrixMulAddKHR` and says not to
assume which invocation holds which element, and a translated GEMM always loads
A and B at per-lane addresses, so that path is closed. The SPIR-V host unrolls K
into two `OpGroupNonUniformShuffle`, a multiply and an add a step, every lane
index the current lane plus a constant (`dl * (k / eb)`), the sixty-four
constants made once. Widening is a bitcast for f32, a shift for bf16,
`OpFConvert` for f16, and a shift up and arithmetic shift down for i8, and
multiply and add stay separate because `lt_mmul` rounds twice.

Found by `spirv-val` at vulkan1.2 for all four types and `tests/assay/spv.sh`
through `spirv-dis` and `spirv-as`. It hasn't run, since every shape wants wave
sixty-four and `lt_vk.c` refuses the 4060 Ti's thirty-two.

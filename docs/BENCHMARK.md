# Benchmark

`make benchmark`, and `make benchmark BENCH=-g` for the GPU arm.

*ALERT* It reads a corpus under `obj/` that a clean clone hasn't got. `make
corpus`, `make gcorpus` and `fatx` build it, otherwise it won't work like it did
on my laptop :-)

Machine: AMD Ryzen 5 7600X (Zen 4), NVIDIA RTX 4060 Ti (sm_89), AMD Radeon
Graphics (Raphael, gfx1036), Windows 11.

## 2026-09-09

Baseline. `LT_OPT` unset.

### Translation, 206 files, 323 kernels

| phase | time | share |
|---|---|---|
| load | 499 us | 2.4% |
| parse | 601 us | 2.9% |
| decode.sass | 728 us | 3.5% |
| decode.gcn | 149 us | 0.7% |
| lower.sass | 4.235 ms | 20.3% |
| lower.gcn | 449 us | 2.1% |
| front.ptx | 7.676 ms | 36.7% |
| emit | 6.569 ms | 31.4% |
| total | 20.9 ms | 100% |

64.7 us a kernel.

### Registers and bytes, guest against emitted

| quantity | n | original | emitted | delta | ratio | over 42 |
|---|---|---|---|---|---|---|
| nv registers | 111 | 9 | 34 | +25 | 3.17x | 10 |
| nv code bytes | 116 | 512 | 2016 | +1504 | 5.29x | |
| gfx1100 VGPRs | 5 | 24 | 46 | +22 | 1.88x | |
| gfx1100 code bytes | 5 | 484 | 2852 | +2368 | 5.32x | |

111 of 111 worse, 0 same, 0 better.

### One extra basic block

| host | ns |
|---|---|
| SASS, 4060 Ti | 434 |
| SPIR-V, 4060 Ti | 4218 |
| SPIR-V, Radeon | 416948 |

### Barrier fences, bytes per barrier

| host | bytes |
|---|---|
| nv | +32 |
| gfx942 | +40 |
| gfx1100 | +48 |
| SPIR-V | +24 |

Timed on the 4060 Ti: test_lds +1.19%, coop_kernel +1.39%, dce_side_effects
-0.42%.

### Noise floor

| arm against itself | B - A | round to round |
|---|---|---|
| original cubin, CUDA | 0.00% | 0.00% to 0.45% |
| SPIR-V, 4060 Ti | -0.40% to +0.69% | 0.51% to 26.5% |
| SPIR-V, Radeon | -3.00% to +11.4% | 2.75% to 92.9% |

CPU: under 10% on a millisecond figure, 30% on a sub-millisecond one.

## 2026-09-10

`regpack` and `spvflow` declared at level 2. Both off unless `LT_OPT=2`.

### Translation, 206 files, 323 kernels

| phase | time | IQR | IQR/med | share |
|---|---|---|---|---|
| load | 424.000 us | 33.075 us | 7.8% | 2.2% |
| parse | 526.050 us | 35.700 us | 6.8% | 2.8% |
| decode.sass | 674.500 us | 23.900 us | 3.5% | 3.5% |
| decode.gcn | 108.650 us | 3.200 us | 2.9% | 0.6% |
| lower.sass | 3.574 ms | 99.175 us | 2.8% | 18.7% |
| lower.gcn | 395.650 us | 14.450 us | 3.7% | 2.1% |
| front.sass | 4.251 ms | 117.675 us | 2.8% | 22.2% |
| front.gcn | 508.400 us | 25.875 us | 5.1% | 2.7% |
| front.ptx | 7.164 ms | 410.300 us | 5.7% | 37.5% |
| emit | 6.132 ms | 197.575 us | 3.2% | 32.1% |
| total | 19.107 ms | 749.075 us | 3.9% | 100.0% |

### Execution, one lane at a time

| kernel | ns/lane | IQR | IQR/med |
|---|---|---|---|
| dev_two.cubin lpick | 211.4 ns | 6.4 ns | 3.0% |
| dev_two.cubin negate | 10.3 ns | 0.3 ns | 2.6% |
| dev_two.cubin twice | 10.7 ns | 0.5 ns | 4.4% |
| dev_two.ptx twice | 3.0 ns | 0.1 ns | 3.3% |
| dev_two.ptx negate | 2.8 ns | 0.1 ns | 3.5% |
| dev_two.ptx lpick | 123.1 ns | 5.4 ns | 4.3% |
| ggml_ct1d.ptx conv_transpose_1d_kernel | 13.224 us | 415.8 ns | 3.1% |
| mtx_vadd.hsaco vector_add | 20.2 ns | 0.4 ns | 2.2% |
| mtx_vadd.ptx vector_add | 9.1 ns | 0.2 ns | 1.7% |
| tile_sgemm_1100.hsaco tsgemm | 241.7 ns | 6.7 ns | 2.8% |
| tile_sgemm_1200.hsaco tsgemm | 245.3 ns | 3.6 ns | 1.5% |
| tile_sgemm_942.hsaco tsgemm | 292.6 ns | 7.7 ns | 2.6% |
| tri_sgemm.ptx sgemm | 692.6 ns | 20.4 ns | 2.9% |
| tri_vadd.cubin vector_add | 19.7 ns | 0.5 ns | 2.3% |
| tri_vadd.hsaco vector_add | 20.0 ns | 0.7 ns | 3.3% |
| tri_vadd.ptx vector_add | 9.1 ns | 0.3 ns | 3.2% |

Nine unmeasured, named in the run: the dpp and mfma kernels the x86 host
refuses, and lane_mix.

### Registers and bytes, `LT_OPT=2`

| quantity | n | original | emitted | delta | ratio | worse | same | better |
|---|---|---|---|---|---|---|---|---|
| nv registers | 111 | 9 | 18 | +9 | 1.76x | 110 | 0 | 1 |
| nv code bytes | 116 | 512 | 2016 | +1504 | 5.29x | 114 | 0 | 2 |
| gfx1100 VGPRs | 5 | 24 | 44 | +20 | 1.71x | 5 | 0 | 0 |
| gfx1100 code bytes | 5 | 484 | 2852 | +2368 | 5.32x | 5 | 0 | 0 |

Over 42 registers: 10 at `LT_OPT=0`, 3 at `LT_OPT=2`.

### 32 extra basic blocks, SPIR-V on the 4060 Ti

| kernel | LT_OPT=0 | LT_OPT=2 | path |
|---|---|---|---|
| vector_add | +29.76% | -0.31% | nested |
| vectorAdd | +34.80% | +0.21% | nested |
| test_loop | +51.35% | +0.15% | nested |
| dce_all_live | +26.89% | +0.16% | nested |
| dce_empty | | -0.32% | nested |
| test_lds | +50.49% | +50.58% | state machine, barrier |
| coop_kernel | +70.51% | +70.02% | state machine, barrier |
| dce_side_effects | | +90.55% | state machine, barrier |

104 of 112 corpus kernels nest, 7 keep the state machine for a barrier, 1 for
a cross-lane operation.

### Noise floor

Widest round to round 10.4%, on exec.dev_two.ptx lpick. Largest arm to arm
2.96%. Same build twice read as no change on every figure.

### Unmeasured

No gfx942 or gfx1100 part in this machine; the gfx1100 figures are static.
`obj/corpus/vector_add.cubin` and `dce_all_live` fault at 65536 groups.
Absolute SPIR-V against absolute SASS: the Vulkan dispatch carries its own
submission cost, so only differences within an arm pair are quoted.

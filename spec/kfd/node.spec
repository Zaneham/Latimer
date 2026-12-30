# The KFD node properties each AMD target presents, one value per line, each with its own source.

isa     kfd
format  devprop
vendor  amd
source  latimer+linux@7d0a66e4bb9081d75c82ec4957c50034cb0ea449

# ---- How a line reads ----
#
#     val TARGET KIND PROPERTY VALUE SOURCE...
#
# TARGET is a name spec/gcn/targets.spec carries and KIND is node, mem or link.
# VALUE is a number, or kern.NAME or sysfs.NAME for a constant those specs
# already derive. SOURCE is a tag spec/SOURCES.md lists and a place in it,
# `probe CARD ...` for a value read off a named card, or `latimer` for what the
# model decides about itself. `operator` is never written here, because an
# operator states a value at run time through LT_TOPO and nowhere else.
#
# A property with no line refuses by name. The names and what would settle
# each one are in src/dev/core/lt_dvtp.c.

# ---- gfx1100 ----
#
# The GC 11.0.0 formulae spec/kfd/kern.spec evaluates, and the dGPU facts
# kfd_crat.c writes for every card. Nothing here is read off a gfx1100's IP
# discovery table, so the gc_info rows have no line.

val gfx1100 node cpu_cores_count            0                         linux k_kfd_crat.c:1024
val gfx1100 node mem_banks_count            1                         latimer
val gfx1100 node io_links_count             1                         linux k_kfd_crat.c:1269
val gfx1100 node p2p_links_count            0                         latimer
val gfx1100 node cpu_core_id_base           0                         linux k_kfd_crat.c:1025
val gfx1100 node simd_id_base               kern.simd_id_base         linux k_kfd_crat.c:38
val gfx1100 node gds_size_in_kb             0                         linux k_kfd_topology.c:454
val gfx1100 node simd_per_cu                kern.simd_per_cu          linux k_gfx_v11_0.c:7396
val gfx1100 node gfx_target_version         kern.gfx_target_version   linux k_kfd_device.c:418
val gfx1100 node vendor_id                  0x1002                    latimer
val gfx1100 node device_id                  0                         latimer
val gfx1100 node location_id                0                         latimer
val gfx1100 node domain                     0                         latimer
val gfx1100 node drm_render_minor           kern.render_minor         linux k_kfd_topology.c:2124
val gfx1100 node hive_id                    0                         latimer
val gfx1100 node num_sdma_xgmi_engines      0                         latimer
val gfx1100 node num_sdma_queues_per_engine kern.sdma_queues_per_engine linux k_kfd_device.c
val gfx1100 node num_cp_queues              kern.cp_queues            linux k_gfx_v11_0.c
val gfx1100 node local_mem_size             0                         linux k_kfd_topology.c:524
val gfx1100 node capability                 kern.capability           linux k_kfd_topology.c:1988
val gfx1100 node debug_prop                 kern.debug_prop           linux k_kfd_topology.c:1988
val gfx1100 node num_xcc                    1                         latimer
val gfx1100 mem  heap_type                  sysfs.mem_heap_type_fb_public latimer
val gfx1100 mem  size_in_bytes              25769803776               latimer
val gfx1100 mem  flags                      0                         linux k_kfd_crat.c
val gfx1100 link type                       sysfs.iolink_type_pciexpress latimer
val gfx1100 link version_major              0                         linux k_kfd_crat.c
val gfx1100 link version_minor              0                         linux k_kfd_crat.c
val gfx1100 link weight                     kern.link_weight_pcie     linux k_kfd_crat.c:1256
val gfx1100 link min_latency                0                         linux k_kfd_crat.c
val gfx1100 link max_latency                0                         linux k_kfd_crat.c
val gfx1100 link recommended_transfer_size  0                         linux k_kfd_crat.c
val gfx1100 link flags                      kern.link_flags           linux k_kfd_topology.c

# ---- gfx942 ----
#
# What holds for any dGPU node, what the model decides for itself, and what
# the part reported on an MI300X. gfx942 is GC 9.4.3 and 9.4.4, not 9.4.2,
# which is Aldebaran and 90010.
#
# The card is read for what describes the part: the gc_info geometry, the
# queue counts, the capability words, the firmware and the clocks. What
# describes where that one card sat stays the model's: its PCI location, its
# XGMI hive and unique id, its VRAM size, which the model's pool replaces. The
# card's 626 cache entries are a file tree Palare does not serve, so
# caches_count has no line.
# The hive is the model's own number. Zero says there isn't one, and then the
# runtime leaves out the fine-grained VRAM pool the card has.

val gfx942  node cpu_cores_count            0                         linux k_kfd_crat.c:1024
val gfx942  node mem_banks_count            1                         latimer
val gfx942  node io_links_count             1                         linux k_kfd_crat.c:1269
val gfx942  node p2p_links_count            0                         latimer
val gfx942  node cpu_core_id_base           0                         linux k_kfd_crat.c:1025
val gfx942  node simd_id_base               0x80001000                linux k_kfd_crat.c:38
val gfx942  node gds_size_in_kb             0                         linux k_kfd_topology.c:454
val gfx942  node gfx_target_version         90402                     linux k_kfd_device.c:348
val gfx942  node vendor_id                  0x1002                    latimer
val gfx942  node device_id                  0                         latimer
val gfx942  node location_id                0                         latimer
val gfx942  node domain                     0                         latimer
val gfx942  node drm_render_minor           128                       linux k_kfd_topology.c:2124
val gfx942  node hive_id                    1                         latimer
val gfx942  node num_sdma_xgmi_engines      0                         latimer
val gfx942  node local_mem_size             0                         linux k_kfd_topology.c:524
val gfx942  node num_xcc                    8                         probe mi300x-gfx942 topology.txt:6382
val gfx942  mem  heap_type                  sysfs.mem_heap_type_fb_public latimer
val gfx942  mem  size_in_bytes              25769803776               latimer
val gfx942  mem  flags                      0                         linux k_kfd_crat.c
val gfx942  link type                       sysfs.iolink_type_pciexpress latimer
val gfx942  link version_major              0                         linux k_kfd_crat.c
val gfx942  link version_minor              0                         linux k_kfd_crat.c
val gfx942  link weight                     20                        linux k_kfd_crat.c:1256
val gfx942  link min_latency                0                         linux k_kfd_crat.c
val gfx942  link max_latency                0                         linux k_kfd_crat.c
val gfx942  link recommended_transfer_size  0                         linux k_kfd_crat.c
val gfx942  node simd_count                 1216                      probe mi300x-gfx942 topology.txt:6346
val gfx942  node max_waves_per_simd         8                         probe mi300x-gfx942 topology.txt:6353
val gfx942  node lds_size_in_kb             64                        probe mi300x-gfx942 topology.txt:6354
val gfx942  node num_gws                    64                        probe mi300x-gfx942 topology.txt:6356
val gfx942  node wave_front_size            64                        probe mi300x-gfx942 topology.txt:6357
val gfx942  node array_count                32                        probe mi300x-gfx942 topology.txt:6358
val gfx942  node simd_arrays_per_engine     1                         probe mi300x-gfx942 topology.txt:6359
val gfx942  node cu_per_simd_array          10                        probe mi300x-gfx942 topology.txt:6360
val gfx942  node simd_per_cu                4                         probe mi300x-gfx942 topology.txt:6361
val gfx942  node max_slots_scratch_cu       32                        probe mi300x-gfx942 topology.txt:6362
val gfx942  node num_sdma_engines           2                         probe mi300x-gfx942 topology.txt:6370
val gfx942  node num_sdma_queues_per_engine 8                         probe mi300x-gfx942 topology.txt:6372
val gfx942  node num_cp_queues              30                        probe mi300x-gfx942 topology.txt:6373
val gfx942  node max_engine_clk_fcompute    2100                      probe mi300x-gfx942 topology.txt:6374
val gfx942  node fw_version                 32960                     probe mi300x-gfx942 topology.txt:6376
val gfx942  node capability                 746037888                 probe mi300x-gfx942 topology.txt:6377
val gfx942  node capability2                0                         probe mi300x-gfx942 topology.txt:6378
val gfx942  node debug_prop                 1511                      probe mi300x-gfx942 topology.txt:6379
val gfx942  node sdma_fw_version            25                        probe mi300x-gfx942 topology.txt:6380
val gfx942  mem  width                      2048                      probe mi300x-gfx942 topology.txt:6338
val gfx942  mem  mem_clk_max                1300                      probe mi300x-gfx942 topology.txt:6339
val gfx942  link min_bandwidth              0                         probe mi300x-gfx942 topology.txt:6329
val gfx942  link max_bandwidth              312                       probe mi300x-gfx942 topology.txt:6330
val gfx942  link flags                      1                         probe mi300x-gfx942 topology.txt:6333

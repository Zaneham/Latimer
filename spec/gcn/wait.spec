# What feeds an AMDGCN wait counter, and where a wait keeps its count.

isa     gcn
format  gcnwait

ctr vm      in gfx900..gfx1151
ctr vs      in gfx1010..gfx1151
ctr lgkm    in gfx900..gfx1151
ctr exp     in gfx900..
ctr load    in gfx1200
ctr store   in gfx1200
ctr sample  in gfx1200
ctr bvh     in gfx1200
ctr ds      in gfx1200
ctr km      in gfx1200

feed smem     ret    lgkm   out  dword  in gfx900..gfx1151
feed smem     ret    km     out  dword  in gfx1200
feed ds       any    lgkm   in   one    in gfx900..gfx1151
feed ds       any    ds     in   one    in gfx1200
feed flat     any    vm     in   one    in gfx900..gfx942
feed global   any    vm     in   one    in gfx900..gfx942
feed scratch  any    vm     in   one    in gfx900..gfx942
feed mubuf    any    vm     in   one    in gfx900..gfx942
feed flat     ret    vm     in   one    in gfx1010..gfx1151
feed flat     noret  vs     in   one    in gfx1010..gfx1151
feed flat     any    lgkm   in   one    in gfx1100..gfx1151
feed global   ret    vm     in   one    in gfx1010..gfx1151
feed global   noret  vs     in   one    in gfx1010..gfx1151
feed scratch  ret    vm     in   one    in gfx1010..gfx1151
feed scratch  noret  vs     in   one    in gfx1010..gfx1151
feed mubuf    ret    vm     in   one    in gfx1010..gfx1151
feed mubuf    noret  vs     in   one    in gfx1010..gfx1151
feed flat     ret    load   in   one    in gfx1200
feed flat     noret  store  in   one    in gfx1200
feed flat     any    ds     in   one    in gfx1200
feed global   ret    load   in   one    in gfx1200
feed global   noret  store  in   one    in gfx1200
feed scratch  ret    load   in   one    in gfx1200
feed scratch  noret  store  in   one    in gfx1200

wait s_waitcnt              vm     0 3 14 15  in gfx900..gfx1030
wait s_waitcnt              exp    4 6        in gfx900..gfx1030
wait s_waitcnt              lgkm   8 11       in gfx900..gfx942
wait s_waitcnt              lgkm   8 13       in gfx1010..gfx1030
wait s_waitcnt              vm     10 15      in gfx1100..gfx1151
wait s_waitcnt              exp    0 2        in gfx1100..gfx1151
wait s_waitcnt              lgkm   4 9        in gfx1100..gfx1151
wait s_waitcnt_vmcnt        vm     0 5   sgpr in gfx1010..gfx1151
wait s_waitcnt_vscnt        vs     0 5   sgpr in gfx1010..gfx1151
wait s_waitcnt_lgkmcnt      lgkm   0 5   sgpr in gfx1010..gfx1151
wait s_waitcnt_expcnt       exp    0 2   sgpr in gfx1010..gfx1151
wait s_wait_loadcnt         load   0 5        in gfx1200
wait s_wait_storecnt        store  0 5        in gfx1200
wait s_wait_samplecnt       sample 0 5        in gfx1200
wait s_wait_bvhcnt          bvh    0 2        in gfx1200
wait s_wait_dscnt           ds     0 5        in gfx1200
wait s_wait_kmcnt           km     0 4        in gfx1200
wait s_wait_expcnt          exp    0 2        in gfx1200
wait s_wait_loadcnt_dscnt   load   8 15       in gfx1200
wait s_wait_loadcnt_dscnt   ds     0 7        in gfx1200
wait s_wait_storecnt_dscnt  store  8 15       in gfx1200
wait s_wait_storecnt_dscnt  ds     0 7        in gfx1200

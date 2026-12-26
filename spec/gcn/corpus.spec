# Kernels to build an AMDGCN corpus out of. An op line is one body written
# once and wrapped twice, as CUDA for Booth and as OpenCL for clang, so the
# same operation arrives through two unrelated code generators. A cu or cl
# line is a body only one of them can read.

isa     gcn
format  corpus
source  latimer

target  gfx900 gfx90a gfx942 gfx1010 gfx1011 gfx1012 gfx1013 gfx1030 gfx1100 gfx1150 gfx1151 gfx1200

op  i32,u32,i64,u64,f32,f64  add    c[i] = a[i] + b[i];
op  i32,u32,i64,u64,f32,f64  sub    c[i] = a[i] - b[i];
op  i32,u32,i64,u64,f32,f64  mul    c[i] = a[i] * b[i];
op  i32,u32,i64,u64,f32,f64  div    c[i] = a[i] / b[i];
op  i32,u32,i64,u64          rem    c[i] = a[i] % b[i];
op  i32,u32,i64,u64          and    c[i] = a[i] & b[i];
op  i32,u32,i64,u64          or     c[i] = a[i] | b[i];
op  i32,u32,i64,u64          xor    c[i] = a[i] ^ b[i];
op  i32,u32,i64,u64          not    c[i] = ~a[i];
op  i32,u32,i64,u64          shl    c[i] = a[i] << 3;
op  i32,u32,i64,u64          shr    c[i] = a[i] >> 3;
op  i32,u32,i64,u64          shv    c[i] = a[i] << (b[i] & 15);
op  i32,i64,f32,f64          neg    c[i] = -a[i];
op  i32,u32,i64,u64,f32,f64  min    c[i] = a[i] < b[i] ? a[i] : b[i];
op  i32,u32,i64,u64,f32,f64  max    c[i] = a[i] > b[i] ? a[i] : b[i];
op  i32,u32,i64,u64,f32,f64  ceq    c[i] = a[i] == b[i] ? a[i] : b[i];
op  i32,u32,i64,u64,f32,f64  clt    c[i] = a[i] < b[i] ? a[i] : b[i];
op  i32,u32,i64,u64,f32,f64  cge    c[i] = a[i] >= b[i] ? a[i] : b[i];
op  i32,u32,f32,f64          mad    c[i] = a[i] * b[i] + a[i];
op  i32,u32,i64,u64,f32,f64  chain  c[i] = (a[i] + b[i]) * (a[i] - b[i]);
op  i32                      i2f    float t = (float)a[i]; c[i] = (int)(t * 3.0f);
op  u32                      u2f    float t = (float)a[i]; c[i] = (unsigned)(t * 3.0f);
op  f32                      f2i    int t = (int)a[i]; c[i] = (float)(t + 1);
op  f32                      f2d    double t = (double)a[i]; c[i] = (float)(t * 2.0);
op  f64                      d2i    int t = (int)a[i]; c[i] = (double)(t + 1);
op  i64                      l2f    double t = (double)a[i]; c[i] = (long long)(t * 2.0);
op  i32,u32,f32,f64          brnch  if (a[i] > b[i]) { c[i] = a[i]; } else { c[i] = b[i]; }
op  i32,u32,f32,f64          loop   $T s = 0; for (int k = 0; k < 16; k = k + 1) { s = s + a[k]; } c[i] = s;
op  i32,f32                  while  $T s = a[i]; int k = 0; while (k < n) { s = s + b[k]; k = k + 1; } c[i] = s;
op  i32,u32,i64,u64,f32,f64  gather c[i] = a[b[i] & 63];
op  i32,u32,f32,f64          strid  c[i] = a[i * 4] + b[i * 4 + 1];

cu  f32   sqrt    c[i] = sqrtf(a[i]);
cu  f32   rsqrt   c[i] = rsqrtf(a[i]);
cu  f32   fabs    c[i] = fabsf(a[i]);
cu  f32   fmin    c[i] = fminf(a[i], b[i]);
cu  f32   fmax    c[i] = fmaxf(a[i], b[i]);
cu  f32   exp     c[i] = expf(a[i]);
cu  f32   log     c[i] = logf(a[i]);
cu  f32   sin     c[i] = sinf(a[i]);
cu  i32   popc    c[i] = __popc(a[i]);
cu  i32   atadd   atomicAdd(&c[0], a[i]);
cu  i32   atmax   atomicMax(&c[0], a[i]);
cu  i32   atexch  atomicExch(&c[0], a[i]);
cu  f32   shmem   __shared__ float s[64]; s[threadIdx.x] = a[i]; __syncthreads(); c[i] = s[63 - threadIdx.x] + b[i];
cu  f32   redux   __shared__ float s[64]; s[threadIdx.x] = a[i]; __syncthreads(); float t = 0.0f; for (int k = 0; k < 64; k = k + 1) { t = t + s[k]; } c[i] = t;
cu  f32   tile    __shared__ float s[64]; float t = 0.0f; for (int j = 0; j < 4; j = j + 1) { s[threadIdx.x] = a[j * 64 + threadIdx.x]; __syncthreads(); t = t + s[threadIdx.x] * b[j]; __syncthreads(); } c[i] = t;
cu  i32   grid2   int j = blockIdx.y * blockDim.y + threadIdx.y; c[i] = a[i] + b[j];

cl  f32   sqrt    c[i] = __builtin_sqrtf(a[i]);
cl  f32   fma     c[i] = __builtin_fmaf(a[i], b[i], a[i]);
cl  f32   fabs    c[i] = __builtin_fabsf(a[i]);
cl  f32   fmin    c[i] = __builtin_fminf(a[i], b[i]);
cl  f32   fmax    c[i] = __builtin_fmaxf(a[i], b[i]);
cl  f32   floor   c[i] = __builtin_floorf(a[i]);
cl  f32   trunc   c[i] = __builtin_truncf(a[i]);
cl  f32   rint    c[i] = __builtin_rintf(a[i]);
cl  f32   exp2    c[i] = __builtin_exp2f(a[i]);
cl  f32   log2    c[i] = __builtin_log2f(a[i]);
cl  i32   popc    c[i] = __builtin_popcount(a[i]);
cl  i32   clz     c[i] = a[i] == 0 ? 0 : __builtin_clz(a[i]);
cl  i32   ctz     c[i] = a[i] == 0 ? 0 : __builtin_ctz(a[i]);
cl  u64   bswap   c[i] = __builtin_bswap64(a[i]);
cl  i32   atadd   __atomic_fetch_add(&c[0], a[i], __ATOMIC_RELAXED);
cl  i32   atmax   __atomic_fetch_or(&c[0], a[i], __ATOMIC_RELAXED);
cl  i32   atxchg  __atomic_exchange_n(&c[0], a[i], __ATOMIC_RELAXED);
cl  f32   shmem   __local float s[64]; int t = (int)__builtin_amdgcn_workitem_id_x(); s[t] = a[i]; __builtin_amdgcn_s_barrier(); c[i] = s[63 - t] + b[i];
cl  f32   redux   __local float s[64]; int t = (int)__builtin_amdgcn_workitem_id_x(); s[t] = a[i]; __builtin_amdgcn_s_barrier(); float q = 0.0f; for (int k = 0; k < 64; k++) { q += s[k]; } c[i] = q;
cl  i32   ballot  c[i] = (int)__builtin_amdgcn_read_exec_lo();
cl  i32   readfl  c[i] = __builtin_amdgcn_readfirstlane(a[i]);
cl  f32   swizz   c[i] = a[i] + b[__builtin_amdgcn_workitem_id_y()];

cl  i32   dpscan  int v = a[i]; v += __builtin_amdgcn_update_dpp(0, v, 0x111, 0xf, 0xf, false); v += __builtin_amdgcn_update_dpp(0, v, 0x112, 0xf, 0xf, false); v += __builtin_amdgcn_update_dpp(0, v, 0x114, 0xf, 0xf, false); c[i] = v;
cl  i32   dpquad  int v = a[i]; int x = __builtin_amdgcn_update_dpp(0, v, 0x1b, 0xf, 0xf, true); int y = __builtin_amdgcn_update_dpp(0, v, 0x140, 0xf, 0xf, true); c[i] = x ^ y;
cl  i32   dpmirr  int v = a[i]; c[i] = __builtin_amdgcn_update_dpp(0, v, 0x141, 0xf, 0xf, true) + __builtin_amdgcn_update_dpp(0, v, 0x125, 0xf, 0xf, true);
cl  i32   dpmove  int v = a[i]; c[i] = __builtin_amdgcn_mov_dpp(v, 0x114, 0xf, 0xf, false) + b[i];
cl  i32   dpeight int v = a[i]; c[i] = __builtin_amdgcn_mov_dpp8(v, 0x05432107u) + __builtin_amdgcn_mov_dpp8(v, 0x76543210u);
cl  u32   sdwbyte uint x = a[i], y = b[i]; uint r = (x & 0xff) + (y & 0xff); r += ((x >> 8) & 0xff) + ((y >> 8) & 0xff); c[i] = r;
cl  u32   sdwword uint x = a[i], y = b[i]; c[i] = ((x >> 8) & 0xff) + ((y >> 16) & 0xff) + ((x & 0xffff) * (y >> 16));

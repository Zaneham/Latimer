/*
 * lt_kshm.c — the LD_PRELOAD shim. Linux only. What the process opens,
 * ioctls and mmaps under /dev/kfd, /dev/dri/renderD* and the KFD sysfs
 * tree reaches the device; everything else reaches the kernel by raw
 * syscall. A store into the doorbell page is caught through userfaultfd
 * and becomes a ring.
 *
 * (c) 2026 Zane Hambly.
 */

#if defined(__linux__)

#define _GNU_SOURCE
#include "lt_kfd.h"
#include "lt_cfg.h"
#include "lt_why.h"
#include "mmap_ids.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/kcmp.h>
#include <linux/userfaultfd.h>

/* Linux 5.13 named it and older headers have not got it. */
#ifdef UFFD_FEATURE_EXACT_ADDRESS
#define LT_UFFD_EXACT UFFD_FEATURE_EXACT_ADDRESS
#else
#define LT_UFFD_EXACT (1u << 11)   /* per linux k_userfaultfd.h:245 */
#endif
#include <pthread.h>
#include <sched.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/sysinfo.h>
#include <sys/sysmacros.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#include <assert.h>

/* ---- Ceilings ---- */

#define SH_PATH   256u
#define SH_ROOT   64u
#define SH_SPIN   4000000u
#define SH_DRMMAJ 226u
#define SH_TOPO   "/topology/"

/* ---- State ---- */

static pthread_mutex_t LK = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  CV = PTHREAD_COND_INITIALIZER;
static pthread_t       TH;
static char            ROOT[SH_ROOT];
static uint8_t         FILEBUF[LT_MAX_KBUF];
static int             POOL = -1, UFD = -1, UFE = 0, KM = 0, RM = 0, TRACE = 0, UP = 0;
static dev_t           KDEV, RDEV;
static ino_t           KINO, RINO;
static uint8_t        *DBP;
static uint8_t         SAW[512];
static uint8_t         ATRY;

/* ---- What the launcher is told ---- */

static void attst(void)
{
    const char      *path = getenv("LT_ATTEST");
    const lt_dvst_t *d;
    long             fd;
    FILE            *f;

    assert(SH_PATH > 0u);
    assert(ATRY <= 1u);

    if (ATRY != 0u) return;
    d = lt_dvix(0u);
    if (d == NULL) return;
    ATRY = 1u;
    if (path == NULL || path[0] == '\0') return;
    fd = syscall(SYS_openat, AT_FDCWD, path,
                 O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC, 0644);
    if (fd < 0) return;
    f = fdopen((int)fd, "a");
    if (f == NULL) { (void)syscall(SYS_close, fd); return; }
    if (lt_dvatt(f) != 0) { (void)fclose(f); return; }
    lt_dvsay("host", lt_dvenm(lt_dveng(d)));
}

static void asay(const char *tag, const char *nm)
{
    assert(tag != NULL);
    assert(nm != NULL);

    attst();
    lt_dvsay(tag, nm);
}

/* ---- Saying what happened ---- */

static void tr(const char *what, const char *name, long a, long b)
{
    char m[SH_PATH];
    int  k;

    assert(what != NULL);
    assert(name != NULL);

    if (!TRACE) return;
    k = snprintf(m, sizeof m, "passing: %-6s %-40s %ld %ld\n", what, name, a, b);
    if (k > 0) (void)!write(2, m, (size_t)k);
}

static void whys(void)
{
    uint32_t n = lt_wn();

    assert(LT_MAX_WHY > 0u);
    assert(n <= LT_MAX_WHY);

    for (uint32_t i = 0u; i < n; i++) {
        const lt_wrec_t *r = lt_wat(i);
        if (r != NULL) asay("hole", lt_wname(r->code));
        if (r != NULL) tr("refuse", lt_wname(r->code), (long)r->a, (long)r->b);
        if (r != NULL) tr("  at", "guest offset", (long)r->at, r->res);
        if (r != NULL && r->what != NULL) tr("  for", r->what, r->res, 0);
    }
    if (n > 0u && lt_wlost() > 0u) tr("refuse", "(more, lost)", (long)lt_wlost(), 0);
    lt_wclr();
}

static int fail(int rc)
{
    assert(rc < 0);
    assert(rc > -4096);

    errno = -rc;
    return -1;
}

/* ---- Which open file holds a device's VM ---- */

typedef struct {
    uint32_t gpu;
    int      held;
} vmh_t;

static vmh_t VMH[LT_MAX_DEV];

static vmh_t *vmslot(uint32_t gpu)
{
    assert(LT_MAX_DEV > 0u);
    assert(sizeof VMH / sizeof VMH[0] == LT_MAX_DEV);

    for (uint32_t i = 0u; i < LT_MAX_DEV; i++)
        if (VMH[i].held != 0 && VMH[i].gpu == gpu) return &VMH[i];
    for (uint32_t i = 0u; i < LT_MAX_DEV; i++)
        if (VMH[i].held == 0) { VMH[i].gpu = gpu; return &VMH[i]; }
    return NULL;
}

static int vmpre(void *arg, vmh_t **slot)
{
    int    fd  = (int)lt_dvg32(arg, LT_KF_ACQUIRE_VM_DRM_FD);
    long   pid = (long)getpid();
    vmh_t *h   = vmslot(lt_dvg32(arg, LT_KF_ACQUIRE_VM_GPU_ID));
    long   cp;

    assert(arg != NULL);
    assert(slot != NULL);

    *slot = h;
    lt_kfid(0u);
    if (h == NULL) return -1;
    if (h->held != 0) {
        if (syscall(SYS_kcmp, pid, pid, KCMP_FILE, h->held - 1, fd) == 0)
            lt_kfid((uint32_t)h->held);
        return -1;
    }
    cp = syscall(SYS_fcntl, fd, F_DUPFD_CLOEXEC, 0);
    if (cp >= 0) lt_kfid((uint32_t)cp + 1u);
    return (int)cp;
}

/* ---- Which of ours a descriptor is ---- */

static int which(int fd)
{
    struct stat st;

    assert(SH_PATH > 0u);
    assert(LT_MAX_KFD > 0u);

    if (!UP || syscall(SYS_fstat, fd, &st) != 0) return 0;
    if (st.st_dev == KDEV && st.st_ino == KINO) return 1;
    if (st.st_dev == RDEV && st.st_ino == RINO) return 2;
    return 0;
}

/* ---- The tree on disk ---- */

static int mkdirs(char *p)
{
    assert(p != NULL);
    assert(p[0] == '/');

    for (uint32_t i = 1u; p[i] != '\0' && i < SH_PATH; i++) {
        if (p[i] != '/') continue;
        p[i] = '\0';
        if (syscall(SYS_mkdirat, AT_FDCWD, p, 0755) != 0 && errno != EEXIST)
            return -1;
        p[i] = '/';
    }
    return 0;
}

static int plant(const char *rel, const void *data, size_t n)
{
    char full[SH_PATH];
    long fd;

    assert(rel != NULL);
    assert(data != NULL || n == 0u);

    if (snprintf(full, sizeof full, "%s%s%s", ROOT, SH_TOPO, rel) >= (int)sizeof full)
        return -1;
    if (mkdirs(full) != 0) return -1;
    fd = syscall(SYS_openat, AT_FDCWD, full, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) return -1;
    if (n != 0u && (size_t)syscall(SYS_write, fd, data, n) != n) { (void)syscall(SYS_close, fd); return -1; }
    (void)syscall(SYS_close, fd);
    return 0;
}

static int forest(void)
{
    assert(ROOT[0] == 0x2F);
    assert(LT_MAX_KBUF >= 4096u);

    for (uint32_t i = 0u; i < lt_ktnum(); i++) {
        int n = lt_ktrd(lt_ktpth(i), (char *)FILEBUF, LT_MAX_KBUF);
        if (n < 0) { tr("sysfs", lt_ktpth(i), n, 0); return -1; }
        if (plant(lt_ktpth(i), FILEBUF, (size_t)n) != 0) return -1;
        tr("sysfs", lt_ktpth(i), n, 0);
        whys();
    }
    return 0;
}

/* ---- What the host is, as the CPU node will report it ---- */

static void host(void)
{
    struct sysinfo si;
    long           n = sysconf(_SC_NPROCESSORS_ONLN);
    unsigned long  mem = 0u;
    uint32_t       mhz = 0u;
    long           fd;

    assert(LT_MAX_DPRP > 0u);
    assert(SH_PATH > 0u);

    if (sysinfo(&si) == 0) mem = si.totalram * si.mem_unit;
    fd = syscall(SYS_openat, AT_FDCWD, "/sys/devices/system/cpu/cpu0/cpufreq/cpuinfo_max_freq",
                 O_RDONLY | O_CLOEXEC);
    if (fd >= 0) {
        char b[32];
        long k = syscall(SYS_read, fd, b, sizeof b - 1u);
        if (k > 0) { b[k] = '\0'; mhz = (uint32_t)(strtoul(b, NULL, 10) / 1000u); }
        (void)syscall(SYS_close, fd);
    }
    (void)lt_dvhst((n > 0) ? (uint32_t)n : 1u, 0u, mem, mhz);
}

static void stated(void)
{
    const char *s = lt_cval(LT_CV_TOPO);
    char        b[SH_PATH];
    char       *p, *q;

    assert(LT_MAX_DPRP > 0u);
    assert(SH_PATH > 0u);

    if (s == NULL) return;
    (void)snprintf(b, sizeof b, "%s", s);
    for (p = b; p != NULL && *p != '\0'; p = q) {
        char *eq;
        q = strchr(p, ',');
        if (q != NULL) *q++ = '\0';
        eq = strchr(p, '=');
        if (eq == NULL) continue;
        *eq = '\0';
        tr("stated", p, (long)strtoull(eq + 1, NULL, 0),
           (long)lt_dvpset(lt_dvix(0u), p, strtoull(eq + 1, NULL, 0)));
    }
}

/* ---- The doorbell page ---- */

static uint64_t rung(uint64_t addr)
{
    volatile uint64_t *slot = (volatile uint64_t *)(uintptr_t)(addr & ~7ull);
    uint64_t old = *slot, v;
    struct uffdio_writeprotect wp;

    assert(DBP != NULL);
    assert(UFD >= 0);

    wp.range.start = (uint64_t)(uintptr_t)DBP;
    wp.range.len   = LT_MM_DBELL_PAGE;
    wp.mode        = 0u;
    (void)ioctl(UFD, UFFDIO_WRITEPROTECT, &wp);
    for (uint32_t i = 0u; i < SH_SPIN && *slot == old; i++) sched_yield();
    v = *slot;
    wp.mode = UFFDIO_WRITEPROTECT_MODE_WP;
    (void)ioctl(UFD, UFFDIO_WRITEPROTECT, &wp);
    /* An AQL doorbell takes the index of the last packet, and the queue wants
       how many there are. The first ring stores 0 over 0, so nothing is seen
       to change and the write pointer says. */
    if (v != old) return v + 1u;
    if (lt_dvqwp(lt_dvix(0u),
                 lt_dvdbas(lt_dvix(0u))
                 | ((addr & ~7ull) - (uintptr_t)DBP), &v) != LT_OK)
        v = old;
    return v;
}

static void *watch(void *arg)
{
    struct uffd_msg msg;

    assert(arg == NULL);
    assert(UFD >= 0);

    for (uint32_t n = 0u; n < 0xFFFFFFFFu; n++) {
        long k = read(UFD, &msg, sizeof msg);
        uint64_t addr, v;
        int rc;
        if (k != (long)sizeof msg) { if (errno == EINTR) continue; break; }
        if (msg.event != UFFD_EVENT_PAGEFAULT
            || (msg.arg.pagefault.flags & UFFD_PAGEFAULT_FLAG_WP) == 0u) continue;
        addr = msg.arg.pagefault.address;
        v = rung(addr);
        pthread_mutex_lock(&LK);
        rc = lt_kring(lt_dvix(0u), (addr & ~7ull) - (uintptr_t)DBP, v);
        tr("ring", "doorbell", (long)((addr & ~7ull) - (uintptr_t)DBP), rc == 0 ? (long)v : (long)rc);
        whys();
        pthread_cond_broadcast(&CV);
        pthread_mutex_unlock(&LK);
    }
    return NULL;
}

/* The runtime doesn't check the doorbell mapping it gets back, so the queue
   has to refuse before there is one. */
static int mute(void)
{
    assert(UFD < 0);
    assert(LT_KE_NODEV < 0);

    if (UFE != 0) (void)fprintf(stderr, "passing: no queue can run, the kernel refused userfaultfd: %s\n", strerror(UFE));
    UFE = 0;
    return (int)LT_WHY(LT_W_KDBELL, LT_KE_NODEV, "userfaultfd", 0u, 0u, 0u);
}

static int dbell(void *addr, size_t len, int flags)
{
    struct uffdio_register reg;
    struct uffdio_writeprotect wp;
    void *p;

    assert(len == LT_MM_DBELL_PAGE);
    assert(addr != NULL || (flags & MAP_FIXED) == 0);

    if (UFD < 0) return mute();
    if (DBP != NULL) return (int)LT_WHY(LT_W_KDBELL, LT_KE_INVAL, "doorbell page twice", 0u, 0u, 0u);
    p = (void *)syscall(SYS_mmap, addr, len, PROT_READ | PROT_WRITE,
                        MAP_PRIVATE | MAP_ANONYMOUS | (flags & MAP_FIXED), -1, 0);
    if (p == MAP_FAILED) return -errno;
    memset(p, 0, len);
    reg.range.start = (uint64_t)(uintptr_t)p;
    reg.range.len   = len;
    reg.mode        = UFFDIO_REGISTER_MODE_WP;
    if (ioctl(UFD, UFFDIO_REGISTER, &reg) != 0) return -errno;
    wp.range = reg.range;
    wp.mode  = UFFDIO_WRITEPROTECT_MODE_WP;
    if (ioctl(UFD, UFFDIO_WRITEPROTECT, &wp) != 0) return -errno;
    DBP = p;
    if (pthread_create(&TH, NULL, watch, NULL) != 0) return LT_KE_NOMEM;
    return 0;
}

/* ---- Coming up ---- */

static int uffd(void)
{
    struct uffdio_api api;

    assert(UFD < 0);
    assert(SH_SPIN > 0u);

    UFD = (int)syscall(SYS_userfaultfd, O_CLOEXEC);
    if (UFD < 0) return -1;
    api.api = UFFD_API;
    api.features = UFFD_FEATURE_PAGEFAULT_FLAG_WP | LT_UFFD_EXACT;
    if (ioctl(UFD, UFFDIO_API, &api) != 0) { UFD = -1; return -1; }
    /* The fault address is what picks the doorbell out of the page, so a
       kernel that rounds it up would ring the first one every time. */
    if ((api.features & LT_UFFD_EXACT) == 0u) { UFD = -1; errno = ENOTSUP; return -1; }
    return 0;
}

static int backing(const char *name, dev_t *dv, ino_t *ino)
{
    char        full[SH_PATH];
    struct stat st;
    long        fd;

    assert(name != NULL);
    assert(dv != NULL);

    if (snprintf(full, sizeof full, "%s/%s", ROOT, name) >= (int)sizeof full) return -1;
    fd = syscall(SYS_openat, AT_FDCWD, full, O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (fd < 0 || syscall(SYS_fstat, fd, &st) != 0) return -1;
    (void)syscall(SYS_close, fd);
    *dv = st.st_dev;
    *ino = st.st_ino;
    return 0;
}

static int setup(void)
{
    char d[SH_PATH];

    assert(SH_PATH >= 64u);
    assert(LT_MAX_KBUF >= 4096u);

    if (UP) return 0;
    TRACE = lt_cval(LT_CV_TRACE) != NULL;
    if (lt_kdini() != LT_OK) return -1;
    host();
    stated();
    (void)snprintf(ROOT, sizeof ROOT, "/tmp/passing-%ld", (long)getpid());
    (void)snprintf(d, sizeof d, "%s/", ROOT);
    if (mkdirs(d) != 0 || forest() != 0) return -1;
    if (backing("kfd", &KDEV, &KINO) != 0 || backing("renderD", &RDEV, &RINO) != 0) return -1;
    POOL = (int)syscall(SYS_memfd_create, "passing-pool", MFD_CLOEXEC);
    if (POOL < 0 || ftruncate(POOL, (off_t)lt_dvpool()) != 0) return -1;
    if (uffd() != 0) { UFE = errno; tr("uffd", "userfaultfd unavailable, doorbells refuse", UFE, 0); }
    UP = 1;
    return 0;
}

/* ---- Paths ---- */

static int ours(const char *path, char *out, size_t n)
{
    size_t k = strlen(LT_TOP_PATH);

    assert(path != NULL);
    assert(out != NULL);

    if (strcmp(path, LT_KFD_PATH) == 0) return 1;
    if (strncmp(path, LT_DRM_PATH, strlen(LT_DRM_PATH)) == 0) return 2;
    if (strncmp(path, LT_TOP_PATH, k) == 0) {
        if (snprintf(out, n, "%s%s%s", ROOT, SH_TOPO, path + k) >= (int)n) return -1;
        return 3;
    }
    return 0;
}

static int devopen(int kind, const char *path, int fl)
{
    char full[SH_PATH];
    int  m;
    long fd;

    assert(kind == 1 || kind == 2);
    assert(path != NULL);

    pthread_mutex_lock(&LK);
    m = (kind == 1) ? lt_kopen(path) : lt_ropen(path);
    if (m > 0 && kind == 1 && KM == 0) KM = m;
    if (m > 0 && kind == 2 && RM == 0) RM = m;
    pthread_mutex_unlock(&LK);
    tr("open", path, m, 0);
    if (m < 0) return fail(m);
    (void)snprintf(full, sizeof full, "%s/%s", ROOT, (kind == 1) ? "kfd" : "renderD");
    fd = syscall(SYS_openat, AT_FDCWD, full, (fl & O_CLOEXEC) | O_RDWR, 0);
    return (int)fd;
}

static int anyopen(const char *path, int fl, mode_t md)
{
    char full[SH_PATH];
    int  k;

    assert(path != NULL);
    assert(SH_PATH > 0u);

    pthread_mutex_lock(&LK);
    k = ours(path, full, sizeof full);
    if (k != 0) k = (setup() == 0) ? ours(path, full, sizeof full) : 0;
    pthread_mutex_unlock(&LK);
    attst();
    if (k == 1 || k == 2) return devopen(k, path, fl);
    if (k == 3) { tr("open", path, 0, 0); path = full; }
    if (k < 0) return fail(LT_KE_INVAL);
    return (int)syscall(SYS_openat, AT_FDCWD, path, fl, md);
}

int open(const char *path, int fl, ...)
{
    va_list ap;
    mode_t  md = 0;

    assert(path != NULL);
    assert(SH_PATH > 0u);

    if (fl & (O_CREAT | O_TMPFILE)) { va_start(ap, fl); md = va_arg(ap, mode_t); va_end(ap); }
    return anyopen(path, fl, md);
}

int open64(const char *path, int fl, ...)
{
    va_list ap;
    mode_t  md = 0;

    assert(path != NULL);
    assert(SH_PATH > 0u);

    if (fl & (O_CREAT | O_TMPFILE)) { va_start(ap, fl); md = va_arg(ap, mode_t); va_end(ap); }
    return anyopen(path, fl | O_LARGEFILE, md);
}

int openat(int dfd, const char *path, int fl, ...)
{
    va_list ap;
    mode_t  md = 0;

    assert(path != NULL);
    assert(SH_PATH > 0u);

    if (fl & (O_CREAT | O_TMPFILE)) { va_start(ap, fl); md = va_arg(ap, mode_t); va_end(ap); }
    if (path[0] == '/') return anyopen(path, fl, md);
    return (int)syscall(SYS_openat, dfd, path, fl, md);
}

int openat64(int dfd, const char *path, int fl, ...)
{
    va_list ap;
    mode_t  md = 0;

    assert(path != NULL);
    assert(SH_PATH > 0u);

    if (fl & (O_CREAT | O_TMPFILE)) { va_start(ap, fl); md = va_arg(ap, mode_t); va_end(ap); }
    if (path[0] == '/') return anyopen(path, fl | O_LARGEFILE, md);
    return (int)syscall(SYS_openat, dfd, path, fl | O_LARGEFILE, md);
}

static int modefl(const char *mode)
{
    int fl;

    assert(mode != NULL);
    assert(SH_PATH > 0u);

    switch (mode[0]) {
    case 'r': fl = O_RDONLY; break;
    case 'w': fl = O_WRONLY | O_CREAT | O_TRUNC; break;
    case 'a': fl = O_WRONLY | O_CREAT | O_APPEND; break;
    default:  return -1;
    }
    for (uint32_t i = 1u; mode[i] != '\0' && i < 8u; i++) {
        if (mode[i] == '+') fl = (fl & ~(O_RDONLY | O_WRONLY)) | O_RDWR;
        if (mode[i] == 'x') fl |= O_EXCL;
        if (mode[i] == 'e') fl |= O_CLOEXEC;
    }
    return fl;
}

FILE *fopen(const char *path, const char *mode)
{
    int fl = modefl(mode), fd;

    assert(path != NULL);
    assert(mode != NULL);

    if (fl < 0) { errno = EINVAL; return NULL; }
    fd = anyopen(path, fl, 0666);
    if (fd < 0) return NULL;
    return fdopen(fd, mode);
}

FILE *fopen64(const char *path, const char *mode)
{
    assert(path != NULL);
    assert(mode != NULL);
    return fopen(path, mode);
}

DIR *opendir(const char *path)
{
    int fd;

    assert(path != NULL);
    assert(SH_PATH > 0u);

    fd = anyopen(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC, 0);
    if (fd < 0) return NULL;
    return fdopendir(fd);
}

/* ---- What a stat of a device node has to say ---- */

static int devstat(int kind, struct stat *st)
{
    assert(st != NULL);
    assert(kind == 1 || kind == 2);

    memset(st, 0, sizeof *st);
    st->st_mode = S_IFCHR | 0666;
    st->st_rdev = (kind == 2) ? makedev(SH_DRMMAJ, 128u) : makedev(10u, 0u);
    st->st_nlink = 1;
    return 0;
}

static int anystat(const char *path, struct stat *st)
{
    char full[SH_PATH];
    int  k;

    assert(path != NULL);
    assert(st != NULL);

    pthread_mutex_lock(&LK);
    k = ours(path, full, sizeof full);
    if (k != 0) k = (setup() == 0) ? ours(path, full, sizeof full) : 0;
    pthread_mutex_unlock(&LK);
    if (k == 1 || k == 2) {
        if (k == 2 && lt_ropen(path) == LT_KE_NOENT) return fail(LT_KE_NOENT);
        return devstat(k, st);
    }
    if (k == 3) path = full;
    if (strcmp(path, "/dev/dri") == 0) {
        memset(st, 0, sizeof *st);
        st->st_mode = S_IFDIR | 0755;
        return 0;
    }
    return (int)syscall(SYS_newfstatat, AT_FDCWD, path, st, 0);
}

int stat(const char *path, struct stat *st)
{
    assert(path != NULL);
    assert(st != NULL);
    return anystat(path, st);
}

int stat64(const char *path, struct stat64 *st)
{
    assert(path != NULL);
    assert(st != NULL);
    return anystat(path, (struct stat *)st);
}

int access(const char *path, int mode)
{
    char full[SH_PATH];
    int  k;

    assert(path != NULL);
    assert(SH_PATH > 0u);

    pthread_mutex_lock(&LK);
    k = ours(path, full, sizeof full);
    if (k != 0) k = (setup() == 0) ? ours(path, full, sizeof full) : 0;
    pthread_mutex_unlock(&LK);
    if (k == 1) return 0;
    if (k == 2) return (lt_ropen(path) == LT_KE_NOENT) ? fail(LT_KE_NOENT) : 0;
    if (k == 3) path = full;
    return (int)syscall(SYS_faccessat, AT_FDCWD, path, mode);
}

/* ---- The calls themselves ---- */

static int waited(int fd, uint32_t req, void *arg)
{
    uint8_t  *a = arg;
    uint32_t  ms = lt_dvg32(a, LT_KF_WAIT_EVENTS_TIMEOUT);
    struct timespec dl;
    int rc;

    assert(arg != NULL);
    assert(fd > 0);

    clock_gettime(CLOCK_REALTIME, &dl);
    dl.tv_sec  += (ms == 0xFFFFFFFFu) ? 3600 : (time_t)(ms / 1000u);
    dl.tv_nsec += (ms == 0xFFFFFFFFu) ? 0 : (long)(ms % 1000u) * 1000000L;
    if (dl.tv_nsec >= 1000000000L) { dl.tv_sec++; dl.tv_nsec -= 1000000000L; }
    pthread_mutex_lock(&LK);
    for (uint32_t i = 0u; i < 0xFFFFFFFFu; i++) {
        rc = lt_kioc(fd, req, arg);
        if (rc != 0 || lt_dvg32(a, LT_KF_WAIT_EVENTS_WAIT_RESULT) == 0u || ms == 0u) break;
        if (pthread_cond_timedwait(&CV, &LK, &dl) == ETIMEDOUT) break;
    }
    pthread_mutex_unlock(&LK);
    return rc;
}

int ioctl(int fd, unsigned long req, ...)
{
    va_list ap;
    void   *arg;
    vmh_t  *h = NULL;
    int     k = which(fd), rc, cp = -1;

    assert(SH_PATH > 0u);
    assert(LT_MAX_KFD > 0u);

    va_start(ap, req);
    arg = va_arg(ap, void *);
    va_end(ap);
    if (k == 0) return (int)syscall(SYS_ioctl, fd, req, arg);

    if (k == 1 && lt_kwhich((uint32_t)req & 0xFFu) == LT_KI_WAIT_EVENTS
        && ((req >> 8) & 0xFFu) == LT_KFD_BASE) {
        rc = waited(KM, (uint32_t)req, arg);
    } else {
        pthread_mutex_lock(&LK);
        if (k == 1 && arg != NULL && ((req >> 8) & 0xFFu) == LT_KFD_BASE
            && lt_kwhich((uint32_t)req & 0xFFu) == LT_KI_ACQUIRE_VM)
            cp = vmpre(arg, &h);
        if (k == 1 && UFD < 0 && ((req >> 8) & 0xFFu) == LT_KFD_BASE
            && lt_kwhich((uint32_t)req & 0xFFu) == LT_KI_CREATE_QUEUE) rc = mute();
        else rc = (k == 1) ? lt_kioc(KM, (uint32_t)req, arg) : lt_rioc(RM, (uint32_t)req, arg);
        if (cp >= 0 && rc == 0 && h != NULL) h->held = cp + 1;
        else if (cp >= 0) (void)syscall(SYS_close, cp);
        pthread_cond_broadcast(&CV);
        pthread_mutex_unlock(&LK);
    }
    tr("ioctl", (k == 1) ? lt_kname(lt_kwhich((uint32_t)req & 0xFFu))
                         : lt_rname((uint32_t)req & 0xFFu), (long)(req & 0xFFu), rc);
    if (SAW[(k == 1 ? 0u : 256u) + ((uint32_t)req & 0xFFu)] == 0u) {
        SAW[(k == 1 ? 0u : 256u) + ((uint32_t)req & 0xFFu)] = 1u;
        asay("call", (k == 1) ? lt_kname(lt_kwhich((uint32_t)req & 0xFFu))
                              : lt_rname((uint32_t)req & 0xFFu));
    }
    whys();
    return (rc < 0) ? fail(rc) : rc;
}

static void *devmap(int k, void *addr, size_t len, int prot, int flags, off_t off)
{
    uint64_t kind = 0u, poff = 0u;
    int      rc;
    void    *p;

    assert(k == 1 || k == 2);
    assert(len != 0u);

    pthread_mutex_lock(&LK);
    if (k == 1) {
        rc = lt_kmmap(KM, (uint64_t)off, len, &kind);
        if (rc == 0 && kind == LT_MM_TYPE_DOORBELL) rc = dbell(addr, len, flags);
        if (rc == 0 && kind == LT_MM_TYPE_DOORBELL) p = DBP;
        else if (rc == 0) p = (void *)syscall(SYS_mmap, addr, len, PROT_READ | PROT_WRITE,
                                              MAP_PRIVATE | MAP_ANONYMOUS | (flags & MAP_FIXED), -1, 0);
        else p = MAP_FAILED;
    } else {
        rc = lt_rmmap(RM, (uint64_t)off, len, &poff);
        p = (rc == 0) ? (void *)syscall(SYS_mmap, addr, len, PROT_READ | PROT_WRITE,
                                        MAP_SHARED | (flags & MAP_FIXED), POOL, (off_t)poff)
                      : MAP_FAILED;
    }
    pthread_mutex_unlock(&LK);
    tr("mmap", (k == 1) ? "kfd" : "render", (long)(off >> 20), (rc < 0) ? rc : (long)len);
    whys();
    (void)prot;
    if (rc < 0) { errno = -rc; return MAP_FAILED; }
    return p;
}

void *mmap(void *addr, size_t len, int prot, int flags, int fd, off_t off)
{
    int k = (fd >= 0) ? which(fd) : 0;

    assert(SH_PATH > 0u);
    assert(LT_MAX_KFD > 0u);

    if (k != 0) return devmap(k, addr, len, prot, flags, off);
    return (void *)syscall(SYS_mmap, addr, len, prot, flags, fd, off);
}

void *mmap64(void *addr, size_t len, int prot, int flags, int fd, off64_t off)
{
    assert(SH_PATH > 0u);
    assert(LT_MAX_KFD > 0u);
    return mmap(addr, len, prot, flags, fd, (off_t)off);
}

int munmap(void *addr, size_t len)
{
    assert(SH_PATH > 0u);
    assert(LT_MAX_KFD > 0u);

    if (DBP != NULL && addr == DBP) { tr("munmap", "doorbell", (long)len, 0); DBP = NULL; }
    return (int)syscall(SYS_munmap, addr, len);
}

int close(int fd)
{
    int k = which(fd);

    assert(SH_PATH > 0u);
    assert(LT_MAX_KFD > 0u);

    if (k != 0) tr("close", (k == 1) ? "kfd" : "render", fd, 0);
    return (int)syscall(SYS_close, fd);
}

#else

int lt_kshmv = 0;

#endif

/*
 * latimer.c — run a program against Latimer's shim instead of the vendor's.
 *
 *   latimer ./a.out [args...]
 *
 * The loader decides which library a program gets, so the launcher arranges
 * for it to decide our way, then reads back what the shim recorded and says
 * whether that is what actually happened.
 *
 * (c) 2026 Zane Hambly.
 */

#ifndef _WIN32
#define _GNU_SOURCE
#endif

#include "lt_ent.h"
#include "hdet.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <sys/stat.h>

#ifdef _WIN32
#  include <windows.h>
#  include <tlhelp32.h>
#  define LN_SHIM "nvcuda.dll"
#  define LN_SEP  "\\"
#else
#  include <dlfcn.h>
#  include <unistd.h>
#  include <sys/types.h>
#  include <sys/wait.h>
#  include <dirent.h>
#  define LN_SHIM "libcuda.so.1"
#  define LN_SEP  "/"
#endif

#define LN_PASS "libpassing.so"

/* ---- Ceilings ---- */

#define LN_PATH  1024u
#define LN_CMD   8192u
#define LN_LINE  512u
#define LN_DEEP  10u
#define LN_DIRS  512u
#define LN_ENTS  8192u
#define LN_POLL  4000u
#define LN_SPIN  2000u
#define LN_HOLE  32u
#define LN_NAME  96u
#define LN_ATTL  8192u

#define LN_ENV   "LT_ATTEST"

/* ---- Exit codes ---- */

#define LN_EARG  2
#define LN_ESET  70
#define LN_ECOLD 71

/* ---- What the shim exports ---- */

typedef const char *(*ln_hnam_t)(void);
typedef uint32_t    (*ln_en_t)(void);
typedef uint32_t    (*ln_esta_t)(uint32_t);

static ln_hnam_t f_hnam;
static ln_en_t   f_en;
static ln_esta_t f_esta;

/* ---- State ---- */

static char     ROOT[LN_PATH];
static char     SHIM[LN_PATH];
static char     PLANT[LN_PATH];
static char     ATT[LN_PATH];
static char     PROG[LN_PATH];
static char     PDIR[LN_PATH];
static char     RUNAS[LN_PATH];
#ifdef _WIN32
static char     STAGE[LN_PATH];
#endif
static char     SEEN[LN_PATH];
static char     SEEN2[LN_PATH];
#ifdef _WIN32
static char     CMD[LN_CMD];
#endif
static char     HERE[LN_PATH];
static char     SUB[LN_PATH];
static char     QUE[LN_DIRS][LN_PATH];
static char     HOLES[LN_HOLE][LN_NAME];
static char     PTXK[LN_HOLE][LN_NAME];
static char     AHOST[64];
static uint32_t QN, QH, QOVR;
static uint32_t NCALL, NHOLE, NSHOWN;
static uint32_t NSASS, NPTX, NPTXS;
static int      QUIET, DRY, FORCE, KEEP, INPLACE;
static const char *DEVS;
static hdet_t   HD;
static hdhost_t HOST;
static const char *SONM = LN_SHIM;
static int      PASSM, INST;

/* ---- Paths ---- */

static long long mtime(const char *p)
{
    struct stat st;

    if (p == NULL || stat(p, &st) != 0) return -1;
    return (long long)st.st_mtime;
}

static int isdir(const char *p)
{
    struct stat st;

    if (p == NULL || stat(p, &st) != 0) return 0;
    return (st.st_mode & S_IFMT) == S_IFDIR;
}

static void when(long long t, char *out, size_t n)
{
    time_t     v = (time_t)t;
    struct tm *g;

    if (t < 0) { (void)snprintf(out, n, "never"); return; }
    g = localtime(&v);
    if (g == NULL || strftime(out, n, "%Y-%m-%d %H:%M:%S", g) == 0u)
        (void)snprintf(out, n, "%lld", t);
}

static void cat(char *out, size_t n, const char *a)
{
    size_t k = strlen(out), la = strlen(a);

    if (n == 0u || k + 1u >= n) return;
    if (la > n - k - 1u) la = n - k - 1u;
    memcpy(out + k, a, la);
    out[k + la] = '\0';
}

static void copy(char *out, size_t n, const char *a)
{
    out[0] = '\0';
    cat(out, n, a);
}

static int join(char *out, size_t n, const char *a, const char *b)
{
    if (strlen(a) + strlen(b) + 2u > n) return -1;
    copy(out, n, a);
    cat(out, n, LN_SEP);
    cat(out, n, b);
    return 0;
}

static void dirof(const char *p, char *out, size_t n)
{
    size_t k;

    copy(out, n, p);
    k = strlen(out);
    while (k > 0u && out[k - 1u] != '/' && out[k - 1u] != '\\') k--;
    if (k <= 1u) { (void)snprintf(out, n, "."); return; }
    out[k - 1u] = '\0';
}

static const char *baseof(const char *p)
{
    const char *s = p;

    for (const char *q = p; *q != '\0'; q++)
        if (*q == '/' || *q == '\\') s = q + 1;
    return s;
}

/* ---- Where this tree is ---- */

static int selfdir(char *out, size_t n)
{
#ifdef _WIN32
    DWORD k = GetModuleFileNameA(NULL, SUB, (DWORD)(sizeof SUB) - 1u);

    if (k == 0u || k >= (DWORD)(sizeof SUB) - 1u) return -1;
    SUB[k] = '\0';
#else
    ssize_t k = readlink("/proc/self/exe", SUB, sizeof SUB - 1u);

    if (k <= 0) return -1;
    SUB[k] = '\0';
#endif
    dirof(SUB, out, n);
    return 0;
}

static int istree(const char *dir)
{
    if (join(HERE, sizeof HERE, dir,
             "src" LN_SEP "dev" LN_SEP "api" LN_SEP "latimer.def") != 0)
        return 0;
    return mtime(HERE) >= 0;
}

static int root(void)
{
    const char *env = getenv("LATIMER_ROOT");

    if (env != NULL && env[0] != '\0') {
        copy(ROOT, sizeof ROOT, env);
        return istree(ROOT) ? 0 : -1;
    }
    if (selfdir(ROOT, sizeof ROOT) != 0) return -1;
    for (uint32_t up = 0; up < LN_DEEP; up++) {
        if (istree(ROOT)) return 0;
        dirof(ROOT, SUB, sizeof SUB);
        if (strcmp(SUB, ROOT) == 0) break;
        copy(ROOT, sizeof ROOT, SUB);
    }
    if (selfdir(ROOT, sizeof ROOT) != 0) return -1;
    if (join(HERE, sizeof HERE, ROOT, LN_SHIM) != 0 || mtime(HERE) < 0) return -1;
    INST = 1;
    return 0;
}

/* ---- How old the shim is ---- */

static void push(const char *p)
{
    if (QN >= LN_DIRS) { QOVR = 1u; return; }
    copy(QUE[QN], LN_PATH, p);
    QN++;
}

static long long scan1(const char *dir, long long best)
{
#ifdef _WIN32
    WIN32_FIND_DATAA fd;
    HANDLE           h;

    if (join(SUB, sizeof SUB, dir, "*") != 0) return best;
    h = FindFirstFileA(SUB, &fd);
    if (h == INVALID_HANDLE_VALUE) return best;
    for (uint32_t g = 0; g < LN_ENTS; g++) {
        if (strcmp(fd.cFileName, ".") != 0 && strcmp(fd.cFileName, "..") != 0) {
            if (join(SUB, sizeof SUB, dir, fd.cFileName) == 0) {
                if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0u) push(SUB);
                else { long long t = mtime(SUB); if (t > best) best = t; }
            }
        }
        if (FindNextFileA(h, &fd) == 0) break;
    }
    (void)FindClose(h);
#else
    DIR *d = opendir(dir);

    if (d == NULL) return best;
    for (uint32_t g = 0; g < LN_ENTS; g++) {
        struct dirent *e = readdir(d);

        if (e == NULL) break;
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) continue;
        if (join(SUB, sizeof SUB, dir, e->d_name) != 0) continue;
        if (isdir(SUB)) push(SUB);
        else { long long t = mtime(SUB); if (t > best) best = t; }
    }
    (void)closedir(d);
#endif
    return best;
}

static long long newest(const char *const *dirs, uint32_t n)
{
    long long best = -1;

    QN = 0u; QH = 0u; QOVR = 0u;
    for (uint32_t i = 0; i < n; i++) {
        if (join(HERE, sizeof HERE, ROOT, dirs[i]) != 0) continue;
        if (isdir(HERE)) push(HERE);
    }
    for (uint32_t g = 0; g < LN_DIRS && QH < QN; g++) {
        copy(HERE, sizeof HERE, QUE[QH]);
        QH++;
        best = scan1(HERE, best);
    }
    return best;
}

/* ---- Asking the shim itself ---- */

static void *sym(void *lib, const char *n)
{
#ifdef _WIN32
    union { FARPROC p; void *v; } u;
    u.p = GetProcAddress((HMODULE)lib, n);
    return u.v;
#else
    return dlsym(lib, n);
#endif
}

static int quiz(const char *path)
{
    union { void *v; ln_hnam_t h; ln_en_t n; ln_esta_t s; } u;
    void *lib;

#ifdef _WIN32
    lib = (void *)LoadLibraryA(path);
#else
    lib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
#endif
    if (lib == NULL) return -1;
    u.v = sym(lib, "lt_hnam"); f_hnam = u.h;
    u.v = sym(lib, "lt_en");   f_en   = u.n;
    u.v = sym(lib, "lt_esta"); f_esta = u.s;
    return (f_hnam != NULL && f_en != NULL && f_esta != NULL) ? 0 : -1;
}

/* ---- What the shim wrote while the program ran ---- */

static void reada(void)
{
    FILE *f = fopen(ATT, "r");
    char  line[LN_LINE];

    NCALL = 0u; NHOLE = 0u; NSHOWN = 0u; AHOST[0] = '\0';
    NSASS = 0u; NPTX = 0u; NPTXS = 0u;
    if (f == NULL) return;
    for (uint32_t g = 0; g < LN_ATTL; g++) {
        if (fgets(line, (int)sizeof line, f) == NULL) break;
        if (strncmp(line, "call ", 5u) == 0) NCALL++;
        else if (strncmp(line, "host ", 5u) == 0) {
            copy(AHOST, sizeof AHOST, line + 5);
            AHOST[strcspn(AHOST, "\r\n")] = '\0';
        }
        else if (strncmp(line, "hole ", 5u) == 0) {
            NHOLE++;
            if (NSHOWN >= LN_HOLE) continue;
            if (sscanf(line + 5, "%95s", HOLES[NSHOWN]) != 1) continue;
            for (uint32_t i = 0; i < NSHOWN; i++)
                if (strcmp(HOLES[i], HOLES[NSHOWN]) == 0) { HOLES[NSHOWN][0] = '\0'; break; }
            if (HOLES[NSHOWN][0] != '\0') NSHOWN++;
        }
        else if (strncmp(line, "sass ", 5u) == 0) NSASS++;
        else if (strncmp(line, "ptx ", 4u) == 0) {
            NPTX++;
            if (NPTXS >= LN_HOLE) continue;
            if (sscanf(line + 4, "%95s", PTXK[NPTXS]) != 1) continue;
            for (uint32_t i = 0; i < NPTXS; i++)
                if (strcmp(PTXK[i], PTXK[NPTXS]) == 0) { PTXK[NPTXS][0] = '\0'; break; }
            if (PTXK[NPTXS][0] != '\0') NPTXS++;
        }
    }
    (void)fclose(f);
}

/* ---- Which library the child really mapped ---- */

#ifdef _WIN32
static void sight(DWORD pid)
{
    HANDLE        s;
    MODULEENTRY32 m;

    if (SEEN[0] != '\0') return;
    s = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, pid);
    if (s == INVALID_HANDLE_VALUE) return;
    m.dwSize = (DWORD)sizeof m;
    if (Module32First(s, &m) != 0) {
        for (uint32_t g = 0; g < LN_ENTS; g++) {
            if (_stricmp(m.szModule, LN_SHIM) == 0) {
                if (SEEN[0] == '\0') copy(SEEN, sizeof SEEN, m.szExePath);
                else if (SEEN2[0] == '\0' && _stricmp(SEEN, m.szExePath) != 0)
                    copy(SEEN2, sizeof SEEN2, m.szExePath);
            }
            if (Module32Next(s, &m) == 0) break;
        }
    }
    (void)CloseHandle(s);
}
#else
static void sight(pid_t pid)
{
    char  path[64];
    char  line[LN_LINE];
    FILE *f;

    if (SEEN[0] != '\0') return;
    (void)snprintf(path, sizeof path, "/proc/%ld/maps", (long)pid);
    f = fopen(path, "r");
    if (f == NULL) return;
    for (uint32_t g = 0; g < LN_ATTL; g++) {
        char *at;

        if (fgets(line, (int)sizeof line, f) == NULL) break;
        if (strstr(line, PASSM ? LN_PASS : "libcuda.so") == NULL) continue;
        at = strchr(line, '/');
        if (at == NULL) continue;
        copy(SEEN, sizeof SEEN, at);
        SEEN[strcspn(SEEN, "\n")] = '\0';
        break;
    }
    (void)fclose(f);
}
#endif

/* ---- What the program links against ---- */

#if defined(__linux__)
static const char *const ROCL[] = {
    "libhsa-runtime64.so", "libamdhip64.so", "libhsakmt.so"
};

static int dynelf(void)
{
    unsigned char eh[64], ph[56];
    FILE         *f = fopen(PROG, "rb");
    uint64_t      off;
    uint16_t      n, sz;
    int           dyn = 0;

    if (f == NULL) return 0;
    if (fread(eh, 1u, sizeof eh, f) != sizeof eh
        || memcmp(eh, "\177ELF", 4u) != 0 || eh[4] != 2) {
        (void)fclose(f);
        return 0;
    }
    memcpy(&off, eh + 32, 8u);
    memcpy(&sz, eh + 54, 2u);
    memcpy(&n, eh + 56, 2u);
    for (uint32_t i = 0; sz == sizeof ph && i < n && i < 256u && !dyn; i++) {
        uint32_t ty;

        if (fseek(f, (long)(off + (uint64_t)i * sz), SEEK_SET) != 0) break;
        if (fread(ph, 1u, sizeof ph, f) != sizeof ph) break;
        memcpy(&ty, ph, 4u);
        if (ty == 3u) dyn = 1;
    }
    (void)fclose(f);
    return dyn;
}

static int rocm(void)
{
    char  line[LN_LINE];
    FILE *f;
    int   fd[2], st = 0, hit = 0;
    pid_t p;

    if (!dynelf() || pipe(fd) != 0) return 0;
    p = fork();
    if (p < 0) { (void)close(fd[0]); (void)close(fd[1]); return 0; }
    if (p == 0) {
        (void)dup2(fd[1], 1);
        (void)close(fd[0]);
        (void)close(fd[1]);
        (void)setenv("LD_TRACE_LOADED_OBJECTS", "1", 1);
        (void)execl(PROG, PROG, (char *)NULL);
        _exit(127);
    }
    (void)close(fd[1]);
    f = fdopen(fd[0], "r");
    if (f == NULL) (void)close(fd[0]);
    for (uint32_t g = 0; f != NULL && g < LN_ATTL; g++) {
        if (fgets(line, (int)sizeof line, f) == NULL) break;
        for (uint32_t i = 0; i < sizeof ROCL / sizeof ROCL[0]; i++)
            if (strstr(line, ROCL[i]) != NULL) hit = 1;
    }
    if (f != NULL) (void)fclose(f);
    (void)waitpid(p, &st, 0);
    return hit;
}
#endif

/* ---- Putting the shim where the loader will find it ---- */

#ifdef _WIN32
static const char *const SET[] = {
    LN_SHIM, "cudart64_12.dll", "cublas64_12.dll", "hsa-runtime64.dll"
};

#define LN_NSET ((uint32_t)(sizeof SET / sizeof SET[0]))

static uint32_t NOVER, NLINK;
static int      TREE;

static int tset(const char *nm)
{
    char p[LN_PATH];

    for (uint32_t i = 0; i < LN_NSET; i++) {
        if (_stricmp(nm, SET[i]) != 0) continue;
        if (join(p, sizeof p, ROOT, SET[i]) != 0) return -1;
        return mtime(p) >= 0 ? (int)i : -1;
    }
    return -1;
}

static int tpath(char *out, const char *base, const char *rel, const char *nm)
{
    char mid[LN_PATH];

    if (rel[0] == '\0') copy(mid, sizeof mid, base);
    else if (join(mid, sizeof mid, base, rel) != 0) return -1;
    if (nm == NULL) { copy(out, LN_PATH, mid); return 0; }
    return join(out, LN_PATH, mid, nm);
}

static int tput(const char *rel, const char *nm, int i)
{
    char src[LN_PATH], dst[LN_PATH];

    if (join(src, sizeof src, ROOT, SET[i]) != 0) return -1;
    if (tpath(dst, STAGE, rel, nm) != 0) return -1;
    if (CopyFileA(src, dst, FALSE) == 0) return -1;
    if (!QUIET) fprintf(stderr, "latimer: Latimer's %s stands in at %s%s%s\n",
                        SET[i], rel, rel[0] != '\0' ? LN_SEP : "", nm);
    return 0;
}

static int tfile(const char *rel, const char *nm, int act, int *hit)
{
    char src[LN_PATH], dst[LN_PATH];
    int    i = tset(nm);
    size_t k = strlen(nm);

    if (i >= 0) *hit = 1;
    if (k > 4u && _stricmp(nm + k - 4u, ".exe") == 0) *hit = 1;
    if (act == 0) { if (i >= 0) NOVER++; return 0; }
    if (i >= 0) return tput(rel, nm, i);
    if (tpath(src, PDIR, rel, nm) != 0 || tpath(dst, STAGE, rel, nm) != 0)
        return -1;
    if (CreateHardLinkA(dst, src, NULL) == 0 && CopyFileA(src, dst, FALSE) == 0)
        return -1;
    NLINK++;
    return 0;
}

static int tfill(const char *rel, int hit)
{
    char dst[LN_PATH];

    if (!hit && rel[0] != '\0') return 0;
    if (tpath(dst, STAGE, rel, SET[0]) != 0) return -1;
    if (mtime(dst) >= 0) return 0;
    return tput(rel, SET[0], 0);
}

static int tdir(const char *rel, int act)
{
    WIN32_FIND_DATAA fd;
    HANDLE           h;
    char             p[LN_PATH], sub[LN_PATH];
    int              hit = 0, bad = 0;
    uint32_t         g;

    if (act != 0 && rel[0] != '\0') {
        if (tpath(p, STAGE, rel, NULL) != 0) return -1;
        if (CreateDirectoryA(p, NULL) == 0 && !isdir(p)) return -1;
    }
    if (tpath(p, PDIR, rel, "*") != 0) return -1;
    h = FindFirstFileA(p, &fd);
    if (h == INVALID_HANDLE_VALUE) return -1;
    for (g = 0; g < LN_ENTS && bad == 0; g++) {
        DWORD at = fd.dwFileAttributes;

        if (strcmp(fd.cFileName, ".") != 0 && strcmp(fd.cFileName, "..") != 0) {
            if ((at & FILE_ATTRIBUTE_DIRECTORY) == 0u)
                bad = tfile(rel, fd.cFileName, act, &hit);
            else if ((at & FILE_ATTRIBUTE_REPARSE_POINT) == 0u) {
                if (rel[0] == '\0') copy(sub, sizeof sub, fd.cFileName);
                else bad = join(sub, sizeof sub, rel, fd.cFileName);
                if (bad == 0) push(sub);
            }
        }
        if (FindNextFileA(h, &fd) == 0) break;
    }
    (void)FindClose(h);
    if (g >= LN_ENTS) QOVR = 1u;
    if (bad != 0) return -1;
    return act != 0 ? tfill(rel, hit) : 0;
}

static int twalk(int act)
{
    QN = 0u; QH = 0u; QOVR = 0u;
    push("");
    for (uint32_t g = 0; g < LN_DIRS && QH < QN; g++) {
        char rel[LN_PATH];

        copy(rel, sizeof rel, QUE[QH]);
        QH++;
        if (tdir(rel, act) != 0) return -1;
    }
    return QOVR != 0u ? -2 : 0;
}

static int same(const char *a, const char *b)
{
    char fa[LN_PATH], fb[LN_PATH];

    if (GetFullPathNameA(a, (DWORD)sizeof fa, fa, NULL) == 0u) return 0;
    if (GetFullPathNameA(b, (DWORD)sizeof fb, fb, NULL) == 0u) return 0;
    return _stricmp(fa, fb) == 0;
}

static int tree(void)
{
    int r;

    if (same(PDIR, ROOT)) return 0;
    NOVER = 0u; NLINK = 0u;
    r = twalk(0);
    if (r == -2) {
        fprintf(stderr, "latimer: %s holds more than the launcher stages, "
                "%u folders or %u files in one of them\n", PDIR, LN_DIRS,
                LN_ENTS);
        return -1;
    }
    if (r != 0 || NOVER == 0u) return r;
    if (twalk(1) != 0) {
        fprintf(stderr, "latimer: could not stage %s, error %lu\n", PDIR,
                (unsigned long)GetLastError());
        TREE = 1;
        return -1;
    }
    TREE = 1;
    if (!QUIET) fprintf(stderr, "latimer: staged %s, %u files linked beside "
                        "Latimer's\n", PDIR, NLINK);
    return 0;
}

static void trm(void)
{
    uint32_t left = 0u;

    if (strstr(STAGE, "latimer-") == NULL) return;
    QN = 0u; QH = 0u; QOVR = 0u;
    push(STAGE);
    for (uint32_t g = 0; g < LN_DIRS && QH < QN; g++) {
        WIN32_FIND_DATAA fd;
        HANDLE           h;
        char             dir[LN_PATH], p[LN_PATH];

        copy(dir, sizeof dir, QUE[QH]);
        QH++;
        if (join(p, sizeof p, dir, "*") != 0) continue;
        h = FindFirstFileA(p, &fd);
        if (h == INVALID_HANDLE_VALUE) continue;
        for (uint32_t k = 0; k < LN_ENTS; k++) {
            if (strcmp(fd.cFileName, ".") != 0 && strcmp(fd.cFileName, "..") != 0
                && join(p, sizeof p, dir, fd.cFileName) == 0) {
                if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0u) push(p);
                else if (DeleteFileA(p) == 0) left++;
            }
            if (FindNextFileA(h, &fd) == 0) break;
        }
        (void)FindClose(h);
    }
    for (uint32_t i = QN; i > 0u; i--) (void)RemoveDirectoryA(QUE[i - 1u]);
    if (left != 0u)
        fprintf(stderr, "latimer: %u staged files would not delete, they are "
                "still under %s\n", left, STAGE);
}

static int stage(void)
{
    char   tmp[LN_PATH];
    char   nm[64];
    size_t k;

    if (INPLACE) {
        if (join(PLANT, sizeof PLANT, PDIR, LN_SHIM) != 0) return -1;
        copy(RUNAS, sizeof RUNAS, PROG);
        if (join(ATT, sizeof ATT, PDIR, "latimer-att.txt") != 0) return -1;
        if (mtime(PLANT) >= 0) {
            fprintf(stderr, "latimer: %s is already there, and overwriting it "
                    "is not mine to do\n", PLANT);
            return -1;
        }
        return CopyFileA(SHIM, PLANT, TRUE) != 0 ? 0 : -1;
    }
    if (GetTempPathA((DWORD)sizeof tmp, tmp) == 0u) return -1;
    k = strlen(tmp);
    (void)snprintf(nm, sizeof nm, "latimer-%lu",
                   (unsigned long)GetCurrentProcessId());
    while (k > 0u && (tmp[k - 1u] == LN_SEP[0] || tmp[k - 1u] == '/')) k--;
    tmp[k] = 0;
    if (join(STAGE, sizeof STAGE, tmp, nm) != 0) return -1;
    if (CreateDirectoryA(STAGE, NULL) == 0 && !isdir(STAGE)) return -1;
    if (join(PLANT, sizeof PLANT, STAGE, LN_SHIM) != 0) return -1;
    if (join(RUNAS, sizeof RUNAS, STAGE, baseof(PROG)) != 0) return -1;
    if (join(ATT, sizeof ATT, STAGE, "latimer-att.txt") != 0) return -1;
    if (tree() != 0) return -1;
    if (TREE) return 0;
    if (CopyFileA(SHIM, PLANT, FALSE) == 0) return -1;
    return CopyFileA(PROG, RUNAS, FALSE) != 0 ? 0 : -1;
}

static void unstage(void)
{
    if (KEEP) return;
    if (TREE) { trm(); return; }
    if (PLANT[0] != '\0') (void)remove(PLANT);
    if (ATT[0]   != '\0') (void)remove(ATT);
    if (INPLACE) return;
    if (RUNAS[0] != '\0') (void)remove(RUNAS);
    if (STAGE[0] != '\0') (void)RemoveDirectoryA(STAGE);
}
#else
static int stage(void)
{
    copy(PLANT, sizeof PLANT, SHIM);
    copy(RUNAS, sizeof RUNAS, PROG);
    (void)snprintf(ATT, sizeof ATT, "/tmp/latimer-att-%ld.txt",
                   (long)getpid());
    return 0;
}

static void unstage(void)
{
    if (KEEP) return;
    if (ATT[0] != '\0') (void)remove(ATT);
}
#endif

/* ---- Running it ---- */

#ifdef _WIN32
static void quote(const char *a)
{
    size_t n = strlen(CMD), bs = 0u;
    int    q = a[0] == '\0' || strpbrk(a, " \t\"") != NULL;
    char   c[2] = { '\0', '\0' };

    if (n != 0u) cat(CMD, sizeof CMD, " ");
    if (!q) { cat(CMD, sizeof CMD, a); return; }
    cat(CMD, sizeof CMD, "\"");
    for (size_t i = 0u; i < LN_CMD && a[i] != '\0'; i++) {
        if (a[i] == '"')
            for (size_t k = 0u; k <= bs && k < LN_CMD; k++)
                cat(CMD, sizeof CMD, "\\");
        bs = a[i] == '\\' ? bs + 1u : 0u;
        c[0] = a[i];
        cat(CMD, sizeof CMD, c);
    }
    for (size_t k = 0u; k < bs && k < LN_CMD; k++) cat(CMD, sizeof CMD, "\\");
    cat(CMD, sizeof CMD, "\"");
}

static int spawn(int argc, char **argv, int *code)
{
    STARTUPINFOA        si;
    PROCESS_INFORMATION pi;
    static char         pth[LN_CMD];
    const char         *old = getenv("PATH");
    DWORD               st = 0u;

    CMD[0] = '\0';
    quote(PROG);
    for (int i = 1; i < argc; i++) quote(argv[i]);

    copy(pth, sizeof pth, PDIR);
    cat(pth, sizeof pth, ";");
    cat(pth, sizeof pth, old != NULL ? old : "");
    (void)SetEnvironmentVariableA("PATH", pth);
    (void)SetEnvironmentVariableA(LN_ENV, ATT);

    memset(&si, 0, sizeof si);
    si.cb = (DWORD)sizeof si;
    memset(&pi, 0, sizeof pi);
    if (CreateProcessA(RUNAS, CMD, NULL, NULL, TRUE, CREATE_SUSPENDED, NULL,
                       NULL, &si, &pi) == 0) {
        fprintf(stderr, "latimer: cannot start %s, error %lu\n", RUNAS,
                (unsigned long)GetLastError());
        return -1;
    }
    (void)ResumeThread(pi.hThread);
    for (uint32_t g = 0; g < LN_POLL; g++) {
        DWORD ms = (SEEN[0] == '\0' && g < LN_SPIN) ? 0u : 5u;

        sight(pi.dwProcessId);
        if (WaitForSingleObject(pi.hProcess, ms) != WAIT_TIMEOUT) break;
    }
    (void)WaitForSingleObject(pi.hProcess, INFINITE);
    (void)GetExitCodeProcess(pi.hProcess, &st);
    (void)CloseHandle(pi.hThread);
    (void)CloseHandle(pi.hProcess);
    *code = (int)st;
    return 0;
}
#else
static void lpath(const char *var)
{
    static char lp[LN_CMD];
    const char *old = getenv(var);

    copy(lp, sizeof lp, ROOT);
    if (old != NULL && old[0] != '\0') {
        cat(lp, sizeof lp, ":");
        cat(lp, sizeof lp, old);
    }
    (void)setenv(var, lp, 1);
}

static int spawn(int argc, char **argv, int *code)
{
    struct timespec nap = { 0, 5000000L };
    pid_t p;
    int   st = 0;

    (void)argc;
    p = fork();
    if (p < 0) { fprintf(stderr, "latimer: cannot fork\n"); return -1; }
    if (p == 0) {
#ifdef __APPLE__
        (void)setenv("DYLD_INSERT_LIBRARIES", SHIM, 1);
        lpath("DYLD_LIBRARY_PATH");
#else
        (void)setenv("LD_PRELOAD", SHIM, 1);
        lpath("LD_LIBRARY_PATH");
#endif
        (void)setenv(LN_ENV, ATT, 1);
        (void)execv(RUNAS, argv);
        fprintf(stderr, "latimer: cannot start %s\n", RUNAS);
        _exit(127);
    }
    for (uint32_t g = 0; g < LN_POLL; g++) {
        sight(p);
        if (waitpid(p, &st, WNOHANG) != 0) break;
        (void)nanosleep(&nap, NULL);
    }
    (void)waitpid(p, &st, 0);
    *code = WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
    return 0;
}
#endif

/* ---- Saying what is about to happen ---- */

static void brief(long long shimt, long long srct)
{
    char     a[64], b[64];
    uint32_t n = f_en(), live = 0u;

    for (uint32_t i = 0; i < n; i++) if (f_esta(i) == LT_E_LIVE) live++;
    when(shimt, a, sizeof a);
    when(srct, b, sizeof b);
    if (QUIET) return;
    fprintf(stderr, "latimer: shim %s, built %s\n", SHIM, a);
    if (INST) fprintf(stderr, "latimer: installed in %s\n", ROOT);
    else fprintf(stderr, "latimer: tree %s, newest source %s%s\n", ROOT, b,
                 QOVR != 0u ? " (the walk hit its ceiling)" : "");
    if (PASSM) {
        fprintf(stderr, "latimer: the program links ROCm, so Palare sits "
                "beneath its own runtime\n");
        return;
    }
    fprintf(stderr, "latimer: api  %u entry points, %u real, %u refuse by name\n",
           n, live, n - live);
}

static int fresh(long long shimt, long long srct)
{
    if (srct <= shimt) return 0;
    fprintf(stderr, "latimer: the shim is older than the tree. run "
            "'make %s', which plain 'make' does not.\n",
            PASSM ? "passing" : "shim");
    if (!FORCE) return -1;
    fprintf(stderr, "latimer: no -f's given ey? running the stale shim anyway\n");
    return 0;
}

static int findp(const char *want)
{
    copy(PROG, sizeof PROG, want);
    if (mtime(PROG) >= 0) return 0;
    copy(PROG, sizeof PROG, want);
    cat(PROG, sizeof PROG, ".exe");
    if (mtime(PROG) >= 0) return 0;
    fprintf(stderr, "latimer: no such program, %s. This takes a program to "
            "run, not a kernel; 'make ltdemo' builds the one this tree "
            "ships, and 'ltrun' takes a kernel on its own\n", want);
    return -1;
}

static int verdict(void)
{
    if (!QUIET) {
        if (SEEN[0] != '\0') fprintf(stderr, "latimer: mapped %s\n", SEEN);
        else fprintf(stderr, "latimer: the loader was not sampled in time\n");
    }
    if (SEEN2[0] != '\0')
        fprintf(stderr, "latimer: a second %s was mapped as well, %s\n",
                SONM, SEEN2);
    if (AHOST[0] == '\0') {
        fprintf(stderr, "latimer: the program never entered Latimer's shim, "
                "so nothing here says the answers came from the translator. "
                "'-n' says which %s it would be handed\n", SONM);
        return LN_ECOLD;
    }
    if (!QUIET)
        fprintf(stderr, "latimer: served %u entry points on %s, %u of them "
                "refused by name\n", NCALL, AHOST, NSHOWN);
    if (!QUIET && NSASS + NPTX != 0u)
        fprintf(stderr, "latimer: translated %u kernel%s, %u from SASS and %u "
                "from PTX\n", NSASS + NPTX, NSASS + NPTX == 1u ? "" : "s",
                NSASS, NPTX);
    for (uint32_t i = 0; i < NPTXS; i++)
        fprintf(stderr, "latimer: tell Zane to hurry up the SASS work, PTX carried "
                "%s not native SASS\n", PTXK[i]);
    for (uint32_t i = 0; i < NSHOWN; i++)
        fprintf(stderr, "latimer: refused %s\n", HOLES[i]);
    return 0;
}

static int usage(FILE *f)
{
    fprintf(f,
"latimer " LT_VERSION " — run an unmodified program against Latimer's driver, not the "
"vendor's.\n"
"\n"
"usage: latimer [options] program [args...]\n"
"       latimer WORD [args...]\n"
"\n"
"  run K           one kernel on the best host here\n"
"  emu K           one kernel on an emulated GPU, the one it was built for\n"
"  doctor          what this machine can use, and one kernel on each host\n"
"  check           the same as doctor\n"
"  list K          the kernels in a file\n"
"  env             every setting you can change\n"
"  trace K NAME    run a kernel and print what Latimer saw\n"
"  debug K NAME    walk a kernel one operation at a time\n"
"  scan K...       lower a pile of kernels and tally what refused\n"
"  asm ...         the SASS assembler\n"
"\n"
"A Tensix kernel is raw words, so name its chip after it, and then any\n"
"device state it starts from:\n"
"  latimer emu kernel.ttx wormhole\n"
"  latimer run kernel.ttx blackhole sem0=1\n"
"\n"
"A program whose name is one of those words is ./run, ./check and so on.\n"
"\n"
"  -n, --dry-run   say what would happen and do not run it\n"
"  -f, --force     run even when the shim is older than the tree\n"
"  -i, --in-place  put the shim beside the program rather than staging a copy\n"
"  -k, --keep      keep the staging directory afterwards\n"
"  -q, --quiet     only the program's own output\n"
"  -d, --device S  the devices to present, each target:host or target:card\n"
"  -h, --help      this\n"
"\n"
"The program asks the loader for " LN_SHIM " and is handed Latimer's, so its\n"
"kernels are translated and run on the host Latimer detects: an AMD or NVIDIA\n"
"card if one is present, else this CPU. LT_HOST=cpu|nv|amd forces one. Nothing\n"
"in the program changes and nothing is recompiled. Afterwards latimer says\n"
"which library the process really mapped and which entry points refused.\n"
"A program that links ROCm is handed " LN_PASS " instead, which answers the\n"
"KFD, the render node and the topology beneath ROCm's own runtime.\n"
"\n"
"  make shim ltdemo\n"
"  latimer ./ltdemo tests/kernels/tri_vadd.cubin\n"
"\n"
"To translate a kernel with no program around it, use latimer run.\n");
    return LN_EARG;
}

static int isopt(const char *a, const char *s, const char *l)
{
    return strcmp(a, s) == 0 || strcmp(a, l) == 0;
}

static int flags(int argc, char **argv)
{
    int k = 1;

    for (; k < argc && argv[k][0] == '-' && argv[k][1] != '\0'; k++) {
        const char *a = argv[k];

        if      (isopt(a, "-n", "--dry-run"))  DRY = 1;
        else if (isopt(a, "-f", "--force"))    FORCE = 1;
        else if (isopt(a, "-i", "--in-place")) INPLACE = 1;
        else if (isopt(a, "-k", "--keep"))     KEEP = 1;
        else if (isopt(a, "-q", "--quiet"))    QUIET = 1;
        else if (isopt(a, "-h", "--help"))     return -2;
        else if (isopt(a, "-d", "--device")) {
            if (k + 1 >= argc) return -1;
            DEVS = argv[++k];
        }
        else {
            fprintf(stderr, "latimer: %s is not an option. '--help' lists "
                    "them\n", a);
            return -1;
        }
    }
    return k;
}

/* ---- Which host, the same detection ltrun uses ---- */

static void setne(const char *n, const char *v)
{
#ifdef _WIN32
    (void)SetEnvironmentVariableA(n, v);
#else
    (void)setenv(n, v, 1);
#endif
}

static void sense(void)
{
    char        set[80];
    const char *on;

    hdet(&HD);
    HOST = hpick(&HD);
    on = (HOST == HD_NV) ? "the NVIDIA card"
       : (HOST == HD_AMD) ? "the AMD card" : "this CPU";
    if (!QUIET) {
        fprintf(stderr, "latimer: present — cpu %s", HD.cpu);
        if (HD.nvok)  fprintf(stderr, ", nvidia %s", HD.nvnm);
        if (HD.amdok) fprintf(stderr, ", amd %s", HD.amdnm);
        fprintf(stderr, "\n");
        fprintf(stderr, "latimer: %s picked; the program's kernels run there\n", on);
    }
    if (HOST == HD_AMD && HD.amdnm[0] != '\0')
        (void)snprintf(set, sizeof set, "%s:card", HD.amdnm);
    else
        (void)snprintf(set, sizeof set, "gfx942:card");
    if (HOST == HD_NV || HOST == HD_AMD) setne("LT_LAENE", set);
    if (DEVS != NULL) setne("LT_LAENE", DEVS);
}

static int ready(long long *shimt, long long *srct)
{
    static const char *const WATCH[] = { "src", "include", "tables" };

    if (root() != 0) {
        fprintf(stderr, "latimer: no Latimer tree above this program and no "
                "%s beside it. Run it from the tree, keep it beside its "
                "shim, or point LATIMER_ROOT at the checkout\n", LN_SHIM);
        return -1;
    }
#if defined(__linux__)
    if (PROG[0] != '\0' && rocm()) { PASSM = 1; SONM = LN_PASS; }
#endif
    if (join(SHIM, sizeof SHIM, ROOT, SONM) != 0) return -1;
    *shimt = mtime(SHIM);
    if (*shimt < 0) {
        fprintf(stderr, "latimer: no %s in %s. run 'make %s', which plain "
                "'make' does not.\n", SONM, ROOT, PASSM ? "passing" : "shim");
        return -1;
    }
    if (quiz(SHIM) != 0) {
        fprintf(stderr, "latimer: %s does not answer as Latimer's shim\n", SHIM);
        return -1;
    }
    *srct = INST ? -1 : newest(WATCH, 3u);
    brief(*shimt, *srct);
    sense();
    if (PASSM && getenv("LT_LAENE") == NULL) {
        fprintf(stderr, "latimer: a ROCm program needs a device set and none "
                "was stated. name one with '--device gfx1100' or LT_LAENE, "
                "each target:host or target:card, separated by commas\n");
        return -1;
    }
    return fresh(*shimt, *srct);
}

/* ---- The other tools, by a word ---- */

typedef struct {
    const char *word;
    const char *tool;
    const char *lead;
} verb_t;

static const verb_t VERB[] = {
    { "run",    "ltrun",  NULL      },
    { "emu",    "ltrun",  "--emu"   },
    { "doctor", "ltrun",  "--check" },
    { "check",  "ltrun",  "--check" },
    { "list",   "ltrun",  "-l"      },
    { "env",    "ltrun",  "--env"   },
    { "trace",  "ltrace", NULL      },
    { "debug",  "ltdbg",  NULL      },
    { "scan",   "scan",   NULL      },
    { "asm",    "ltas",   NULL      }
};

#define LN_NVERB ((uint32_t)(sizeof VERB / sizeof VERB[0]))
#define LN_VARG  256

static int hand(const verb_t *v, int argc, char **argv)
{
    static char dir[LN_PATH], tool[LN_PATH], name[64];

    if (argc < 0 || argc > LN_VARG) {
        fprintf(stderr, "latimer: can't park your arguments there mate, %s takes "
                "at most %d\n", v->word, LN_VARG);
        return LN_EARG;
    }
    copy(name, sizeof name, v->tool);
#ifdef _WIN32
    cat(name, sizeof name, ".exe");
#endif
    if (selfdir(dir, sizeof dir) != 0 || join(tool, sizeof tool, dir, name) != 0
        || mtime(tool) < 0) {
        fprintf(stderr, "latimer: %s needs %s next to this program, and it is not "
                "there. run 'make %s' so the thing actually can work\n",
                v->word, name, v->tool);
        return LN_ESET;
    }
#ifdef _WIN32
    {
        STARTUPINFOA        si;
        PROCESS_INFORMATION pi;
        DWORD               st = 0u;

        CMD[0] = '\0';
        quote(tool);
        if (v->lead != NULL) quote(v->lead);
        for (int i = 0; i < argc; i++) quote(argv[i]);
        memset(&si, 0, sizeof si);
        si.cb = (DWORD)sizeof si;
        memset(&pi, 0, sizeof pi);
        if (CreateProcessA(tool, CMD, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi) == 0) {
            fprintf(stderr, "latimer: cannot start %s, error %lu\n", tool,
                    (unsigned long)GetLastError());
            return LN_ESET;
        }
        (void)WaitForSingleObject(pi.hProcess, INFINITE);
        (void)GetExitCodeProcess(pi.hProcess, &st);
        (void)CloseHandle(pi.hThread);
        (void)CloseHandle(pi.hProcess);
        return (int)st;
    }
#else
    {
        static char *av[LN_VARG + 3];
        int          n = 0;

        av[n++] = tool;
        if (v->lead != NULL) {
            static char lead[32];
            copy(lead, sizeof lead, v->lead);
            av[n++] = lead;
        }
        for (int i = 0; i < argc; i++) av[n++] = argv[i];
        av[n] = NULL;
        (void)execv(tool, av);
        fprintf(stderr, "latimer: cannot start %s\n", tool);
        return LN_ESET;
    }
#endif
}

int main(int argc, char **argv)
{
    long long shimt = -1, srct = -1;
    int       k, code = 0, v;

    for (uint32_t i = 0; argc > 1 && i < LN_NVERB; i++)
        if (strcmp(argv[1], VERB[i].word) == 0)
            return hand(&VERB[i], argc - 2, argv + 2);
    if (argc > 1 && strcmp(argv[1], "help") == 0) return usage(stdout) - LN_EARG;

    k = flags(argc, argv);
    if (k == -2)                      return usage(stdout) - LN_EARG;
    if (k < 0 || (k >= argc && !DRY)) return usage(stderr);
    if (k < argc && findp(argv[k]) != 0) return LN_ESET;
    if (ready(&shimt, &srct) != 0)    return LN_ESET;
    if (k >= argc)                    return 0;

    dirof(PROG, PDIR, sizeof PDIR);
    if (stage() != 0) {
        fprintf(stderr, "latimer: cannot put %s where %s will load it\n",
                SONM, PROG);
        unstage();
        return LN_ESET;
    }
    (void)remove(ATT);
    if (!QUIET) fprintf(stderr, "latimer: %s runs against %s\n", baseof(PROG), PLANT);
    if (DRY) { unstage(); return 0; }

    if (spawn(argc - k, argv + k, &code) != 0) { unstage(); return LN_ESET; }
    reada();
    v = verdict();
    unstage();
    return v != 0 ? v : code;
}

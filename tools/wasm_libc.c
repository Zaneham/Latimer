/*
 * wasm_libc.c — self-contained freestanding C99 runtime for Latimer WebAssembly.
 *
 * Provides memory, string, bounded memory-stream printf/stdio, assertion panic
 * capture, and IEEE-754 elementary math so latimer.wasm links with stock LLVM
 * clang + wasm-ld and runs with zero external host imports.
 *
 * (c) 2026 Zane Hambly.
 */

#include <assert.h>
#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ---- Panic diagnostics readable from host before/after trap ---- */

static char STDBUF[4096];
static FILE STD_OUT = { STDBUF, sizeof STDBUF, 0u };
static FILE STD_ERR = { STDBUF, sizeof STDBUF, 0u };

FILE *stdout = &STD_OUT;
FILE *stderr = &STD_ERR;

static char PANIC_BUF[512];

/*
 * ltw_panic_msg — return the static NUL-terminated buffer holding last assert failure.
 *
 * Returns pointer to PANIC_BUF in Wasm linear memory.
 */
__attribute__((visibility("default")))
const char *ltw_panic_msg(void);
const char *
ltw_panic_msg(void)
{
    return PANIC_BUF;
}

/*
 * __lt_wasm_assert_fail — record a failed assertion into PANIC_BUF and trap.
 *
 * @expr: stringified assertion expression.
 * @file: source file path where the assertion failed.
 * @line: 1-based source line number.
 */
void
__lt_wasm_assert_fail(const char *expr, const char *file, int line)
{
    (void)snprintf(PANIC_BUF, sizeof PANIC_BUF, "assert(%s) at %s:%d",
                   expr != NULL ? expr : "?",
                   file != NULL ? file : "?", line);
    __builtin_trap();
}

/*
 * abort — record an abort diagnostic in PANIC_BUF and trap the Wasm module.
 */
void
abort(void)
{
    (void)snprintf(PANIC_BUF, sizeof PANIC_BUF, "abort()");
    __builtin_trap();
}

/*
 * getenv — query host environment variable (always NULL in freestanding Wasm).
 *
 * @name: NUL-terminated variable name.
 * Returns NULL; configuration uses lt_cfset() and lt_cfput().
 */
char *
getenv(const char *name)
{
    (void)name;
    return NULL;
}

/*
 * time — return current epoch timestamp (-1 in freestanding Wasm).
 *
 * @tloc: optional output pointer receiving (time_t)-1.
 * Returns (time_t)-1.
 */
time_t
time(time_t *tloc)
{
    if (tloc != NULL) *tloc = (time_t)-1;
    return (time_t)-1;
}

/*
 * localtime — convert epoch timestamp to broken-down time (NULL in freestanding Wasm).
 *
 * @timer: pointer to epoch timestamp.
 * Returns NULL.
 */
struct tm *
localtime(const time_t *timer)
{
    (void)timer;
    return NULL;
}

/*
 * clock — return elapsed processor ticks (0 in freestanding Wasm).
 *
 * Returns 0.
 */
clock_t
clock(void)
{
    return 0;
}

/* ---- Memory and string routines ---- */

/*
 * memcpy — copy @n bytes from non-overlapping @src to @dst.
 *
 * @dst: destination byte buffer.
 * @src: source byte buffer.
 * @n:   number of bytes to copy.
 * Returns @dst.
 */
void *
memcpy(void *dst, const void *src, size_t n)
{
    unsigned char       *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;

    for (size_t i = 0u; i < n; i++) d[i] = s[i];
    return dst;
}

/*
 * memmove — copy @n bytes from potentially overlapping @src to @dst.
 *
 * @dst: destination byte buffer.
 * @src: source byte buffer.
 * @n:   number of bytes to copy.
 * Returns @dst.
 */
void *
memmove(void *dst, const void *src, size_t n)
{
    unsigned char       *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;

    if (d < s || d >= s + n) {
        for (size_t i = 0u; i < n; i++) d[i] = s[i];
    } else {
        for (size_t i = n; i > 0u; i--) d[i - 1u] = s[i - 1u];
    }
    return dst;
}

/*
 * memset — fill @n bytes at @dst with unsigned byte @c.
 *
 * @dst: destination byte buffer.
 * @c:   fill byte value.
 * @n:   number of bytes to write.
 * Returns @dst.
 */
void *
memset(void *dst, int c, size_t n)
{
    unsigned char *d = (unsigned char *)dst;
    unsigned char  v = (unsigned char)c;

    for (size_t i = 0u; i < n; i++) d[i] = v;
    return dst;
}

/*
 * memcmp — lexicographically compare @n unsigned bytes at @a and @b.
 *
 * @a: first byte buffer.
 * @b: second byte buffer.
 * @n: number of bytes to compare.
 * Returns <0, 0, or >0 according to the first differing byte.
 */
int
memcmp(const void *a, const void *b, size_t n)
{
    const unsigned char *p = (const unsigned char *)a;
    const unsigned char *q = (const unsigned char *)b;

    for (size_t i = 0u; i < n; i++) {
        if (p[i] != q[i]) return (int)p[i] - (int)q[i];
    }
    return 0;
}

/*
 * memchr — locate first occurrence of byte @c in the first @n bytes of @s.
 *
 * @s: byte buffer to scan.
 * @c: byte value to locate (converted to unsigned char).
 * @n: maximum number of bytes to inspect.
 * Returns pointer to matching byte in @s, or NULL if absent.
 */
void *
memchr(const void *s, int c, size_t n)
{
    const unsigned char *p = (const unsigned char *)s;
    unsigned char        v = (unsigned char)c;

    for (size_t i = 0u; i < n; i++) {
        if (p[i] == v) return (void *)(uintptr_t)(p + i);
    }
    return NULL;
}

/*
 * strlen — compute byte length of NUL-terminated string @s.
 *
 * @s: NUL-terminated input string.
 * Returns number of bytes before terminating NUL.
 */
size_t
strlen(const char *s)
{
    size_t n = 0u;

    while (s[n] != '\0') n++;
    return n;
}

/*
 * strcmp — compare NUL-terminated strings @a and @b.
 *
 * @a: first NUL-terminated string.
 * @b: second NUL-terminated string.
 * Returns <0, 0, or >0 according to unsigned char order.
 */
int
strcmp(const char *a, const char *b)
{
    size_t i = 0u;

    while (a[i] != '\0' && a[i] == b[i]) i++;
    return (int)(unsigned char)a[i] - (int)(unsigned char)b[i];
}

/*
 * strncmp — compare at most @n bytes of NUL-terminated strings @a and @b.
 *
 * @a: first string.
 * @b: second string.
 * @n: maximum bytes to compare.
 * Returns <0, 0, or >0 according to unsigned char order.
 */
int
strncmp(const char *a, const char *b, size_t n)
{
    for (size_t i = 0u; i < n; i++) {
        if (a[i] != b[i] || a[i] == '\0')
            return (int)(unsigned char)a[i] - (int)(unsigned char)b[i];
    }
    return 0;
}

/*
 * strchr — locate first occurrence of character @c inside @s.
 *
 * @s: NUL-terminated string to scan.
 * @c: target character (may be '\0').
 * Returns pointer to matching character in @s, or NULL if absent.
 */
char *
strchr(const char *s, int c)
{
    char ch = (char)c;

    for (size_t i = 0u;; i++) {
        if (s[i] == ch) return (char *)(uintptr_t)(s + i);
        if (s[i] == '\0') return NULL;
    }
}

/*
 * strstr — locate first occurrence of substring @nd inside @hay.
 *
 * @hay: NUL-terminated haystack string.
 * @nd:  NUL-terminated needle string.
 * Returns pointer to start of match in @hay, or NULL if absent.
 */
char *
strstr(const char *hay, const char *nd)
{
    size_t nl = strlen(nd);

    if (nl == 0u) return (char *)(uintptr_t)hay;
    for (size_t i = 0u; hay[i] != '\0'; i++) {
        if (strncmp(hay + i, nd, nl) == 0)
            return (char *)(uintptr_t)(hay + i);
    }
    return NULL;
}

/* ---- Bounded printf formatter and memory-backed FILE streams ---- */

/*
 * wput1 — append one character to a bounded vsnprintf cursor.
 *
 * @dst: destination buffer (may be NULL when @cap == 0).
 * @cap: total capacity of @dst.
 * @at:  in/out total characters emitted so far.
 * @ch:  character to append.
 */
static void
wput1(char *dst, size_t cap, size_t *at, char ch)
{
    if (dst != NULL && cap > 0u && *at + 1u < cap) dst[*at] = ch;
    (*at)++;
}

/*
 * wpad — emit @n copies of padding character @ch.
 *
 * @dst: destination buffer.
 * @cap: capacity of @dst.
 * @at:  in/out character counter.
 * @ch:  pad character (' ' or '0').
 * @n:   count of pad characters.
 */
static void
wpad(char *dst, size_t cap, size_t *at, char ch, int n)
{
    for (int i = 0; i < n; i++) wput1(dst, cap, at, ch);
}

/*
 * wuint — format an unsigned 64-bit integer with width, zero-pad, alt, and sign.
 *
 * @dst:  destination buffer.
 * @cap:  capacity of @dst.
 * @at:   in/out character counter.
 * @v:    magnitude to format.
 * @base: numeric radix (8, 10, or 16).
 * @up:   non-zero for uppercase hex digits.
 * @sgn:  optional sign character ('-' or '\0').
 * @alt:  non-zero to prefix "0x" / "0X" when @base == 16 and @v != 0.
 * @lft:  non-zero for left-aligned field padding.
 * @zpd:  non-zero for '0' padding instead of spaces.
 * @wid:  minimum field width.
 */
static void
wuint(char *dst, size_t cap, size_t *at, uint64_t v, uint32_t base, int up,
      char sgn, int alt, int lft, int zpd, int wid)
{
    const char *dg = up ? "0123456789ABCDEF" : "0123456789abcdef";
    char        tmp[32];
    int         n = 0, pfx = 0, pad;

    if (v == 0u) tmp[n++] = '0';
    while (v != 0u) {
        tmp[n++] = dg[v % base];
        v /= base;
    }
    if (sgn != '\0') pfx += 1;
    if (alt && base == 16u && !(n == 1 && tmp[0] == '0')) pfx += 2;
    pad = wid - (n + pfx);

    if (!lft && !zpd) wpad(dst, cap, at, ' ', pad);
    if (sgn != '\0') wput1(dst, cap, at, sgn);
    if (alt && base == 16u && !(n == 1 && tmp[0] == '0')) {
        wput1(dst, cap, at, '0');
        wput1(dst, cap, at, up ? 'X' : 'x');
    }
    if (!lft && zpd) wpad(dst, cap, at, '0', pad);
    for (int i = n - 1; i >= 0; i--) wput1(dst, cap, at, tmp[i]);
    if (lft) wpad(dst, cap, at, ' ', pad);
}

/*
 * wflt — format a basic floating-point value for %f / %g diagnostics.
 *
 * @dst: destination buffer.
 * @cap: capacity of @dst.
 * @at:  in/out character counter.
 * @d:   floating-point value.
 */
static void
wflt(char *dst, size_t cap, size_t *at, double d)
{
    uint64_t ip, fp;

    if (d != d) {
        const char *s = "nan";
        for (int i = 0; s[i] != '\0'; i++) wput1(dst, cap, at, s[i]);
        return;
    }
    if (d < 0.0) { wput1(dst, cap, at, '-'); d = -d; }
    if (d > 1e18) {
        const char *s = "inf";
        for (int i = 0; s[i] != '\0'; i++) wput1(dst, cap, at, s[i]);
        return;
    }
    ip = (uint64_t)d;
    fp = (uint64_t)((d - (double)ip) * 1000000.0 + 0.5);
    if (fp >= 1000000ull) { ip++; fp -= 1000000ull; }
    wuint(dst, cap, at, ip, 10u, 0, '\0', 0, 0, 0, 0);
    wput1(dst, cap, at, '.');
    wuint(dst, cap, at, fp, 10u, 0, '\0', 0, 0, 1, 6);
}

/*
 * vsnprintf — format @ap into bounded buffer @str of capacity @size.
 *
 * @str:  destination buffer (may be NULL when @size == 0).
 * @size: total capacity of @str including NUL.
 * @fmt:  printf format string.
 * @ap:   variadic argument list.
 * Returns total characters formatted (excluding terminating NUL).
 */
int
vsnprintf(char *str, size_t size, const char *fmt, va_list ap)
{
    size_t at = 0u;

    for (size_t i = 0u; fmt[i] != '\0'; i++) {
        int lft = 0, zpd = 0, alt = 0, wid = 0, prc = -1, lng = 0;

        if (fmt[i] != '%') { wput1(str, size, &at, fmt[i]); continue; }
        i++;
        while (fmt[i] == '-' || fmt[i] == '0' || fmt[i] == '#'
               || fmt[i] == ' ' || fmt[i] == '+') {
            if (fmt[i] == '-') lft = 1;
            if (fmt[i] == '0') zpd = 1;
            if (fmt[i] == '#') alt = 1;
            i++;
        }
        if (fmt[i] == '*') { wid = va_arg(ap, int); i++; }
        else while (fmt[i] >= '0' && fmt[i] <= '9') {
            wid = wid * 10 + (fmt[i] - '0');
            i++;
        }
        if (fmt[i] == '.') {
            i++;
            prc = 0;
            if (fmt[i] == '*') { prc = va_arg(ap, int); i++; }
            else while (fmt[i] >= '0' && fmt[i] <= '9') {
                prc = prc * 10 + (fmt[i] - '0');
                i++;
            }
        }
        while (fmt[i] == 'l' || fmt[i] == 'z' || fmt[i] == 'h') {
            if (fmt[i] == 'l') lng++;
            if (fmt[i] == 'z') lng = 1;
            i++;
        }
        if (fmt[i] == '\0') break;
        switch (fmt[i]) {
        case '%':
            wput1(str, size, &at, '%');
            break;
        case 'c': {
            char c = (char)va_arg(ap, int);
            if (!lft) wpad(str, size, &at, ' ', wid - 1);
            wput1(str, size, &at, c);
            if (lft) wpad(str, size, &at, ' ', wid - 1);
            break;
        }
        case 's': {
            const char *s = va_arg(ap, const char *);
            int         n = 0;
            if (s == NULL) s = "(null)";
            while (s[n] != '\0' && (prc < 0 || n < prc)) n++;
            if (!lft) wpad(str, size, &at, ' ', wid - n);
            for (int k = 0; k < n; k++) wput1(str, size, &at, s[k]);
            if (lft) wpad(str, size, &at, ' ', wid - n);
            break;
        }
        case 'd': case 'i': {
            int64_t  sv = (lng >= 2) ? va_arg(ap, long long)
                        : (lng == 1) ? (int64_t)va_arg(ap, long)
                                     : (int64_t)va_arg(ap, int);
            uint64_t uv = (sv < 0) ? (0ull - (uint64_t)sv) : (uint64_t)sv;
            wuint(str, size, &at, uv, 10u, 0, (sv < 0) ? '-' : '\0',
                  0, lft, zpd, wid);
            break;
        }
        case 'u': case 'o': case 'x': case 'X': case 'p': {
            uint32_t b = (fmt[i] == 'o') ? 8u : (fmt[i] == 'u') ? 10u : 16u;
            uint64_t uv;
            if (fmt[i] == 'p') {
                uv  = (uint64_t)(uintptr_t)va_arg(ap, void *);
                alt = 1;
            } else {
                uv = (lng >= 2) ? va_arg(ap, unsigned long long)
                   : (lng == 1) ? (uint64_t)va_arg(ap, unsigned long)
                                : (uint64_t)va_arg(ap, unsigned int);
            }
            wuint(str, size, &at, uv, b, fmt[i] == 'X', '\0', alt, lft, zpd, wid);
            break;
        }
        case 'f': case 'g': case 'e': case 'E':
            wflt(str, size, &at, va_arg(ap, double));
            break;
        default:
            wput1(str, size, &at, fmt[i]);
            break;
        }
    }
    if (str != NULL && size > 0u) {
        size_t z = (at < size) ? at : (size - 1u);
        str[z] = '\0';
    }
    return (int)at;
}

/*
 * snprintf — format variadic arguments into bounded buffer @str.
 *
 * @str:  destination buffer.
 * @size: total capacity of @str including NUL.
 * @fmt:  printf format string.
 * Returns total characters formatted (excluding terminating NUL).
 */
int
snprintf(char *str, size_t size, const char *fmt, ...)
{
    va_list ap;
    int     n;

    va_start(ap, fmt);
    n = vsnprintf(str, size, fmt, ap);
    va_end(ap);
    return n;
}

/*
 * fprintf — format variadic arguments into memory-backed stream @stream.
 *
 * @stream: target memory FILE sink.
 * @fmt:    printf format string.
 * Returns number of characters formatted.
 */
int
fprintf(FILE *stream, const char *fmt, ...)
{
    va_list ap;
    size_t  rem;
    int     n;

    if (stream == NULL || stream->buf == NULL || stream->cap == 0u) return 0;
    rem = (stream->len < stream->cap) ? (stream->cap - stream->len) : 0u;
    va_start(ap, fmt);
    n = vsnprintf(rem > 0u ? (stream->buf + stream->len) : NULL, rem, fmt, ap);
    va_end(ap);
    if (n > 0) {
        size_t adv = (size_t)n;
        stream->len = (stream->len + adv < stream->cap)
                    ? (stream->len + adv) : (stream->cap - 1u);
        stream->buf[stream->len] = '\0';
    }
    return n;
}

/*
 * printf — format variadic arguments into the static stdout buffer.
 *
 * @fmt: printf format string.
 * Returns number of characters formatted.
 */
int
printf(const char *fmt, ...)
{
    va_list ap;
    size_t  rem;
    int     n;

    rem = (stdout->len < stdout->cap) ? (stdout->cap - stdout->len) : 0u;
    va_start(ap, fmt);
    n = vsnprintf(rem > 0u ? (stdout->buf + stdout->len) : NULL, rem, fmt, ap);
    va_end(ap);
    if (n > 0 && stdout->cap > 0u) {
        size_t adv = (size_t)n;
        stdout->len = (stdout->len + adv < stdout->cap)
                    ? (stdout->len + adv) : (stdout->cap - 1u);
        stdout->buf[stdout->len] = '\0';
    }
    return n;
}

/*
 * fputc — append byte @c to memory-backed stream @stream.
 *
 * @c:      character byte to write.
 * @stream: target memory FILE sink.
 * Returns (unsigned char)@c on success, or EOF if @stream is invalid.
 */
int
fputc(int c, FILE *stream)
{
    if (stream == NULL || stream->buf == NULL || stream->cap == 0u) return EOF;
    if (stream->len + 1u < stream->cap) {
        stream->buf[stream->len++] = (char)c;
        stream->buf[stream->len]   = '\0';
    }
    return (unsigned char)c;
}

/*
 * fputs — append NUL-terminated string @s to memory-backed stream @stream.
 *
 * @s:      NUL-terminated string to write.
 * @stream: target memory FILE sink.
 * Returns 0 on success, or EOF if @s or @stream is NULL.
 */
int
fputs(const char *s, FILE *stream)
{
    if (s == NULL || stream == NULL) return EOF;
    for (size_t i = 0u; s[i] != '\0'; i++) (void)fputc((unsigned char)s[i], stream);
    return 0;
}

/*
 * fflush — flush buffered output on @stream (no-op for memory-backed FILE).
 *
 * @stream: target FILE stream.
 * Returns 0.
 */
int
fflush(FILE *stream)
{
    (void)stream;
    return 0;
}

/*
 * fopen — open a host filesystem path (always NULL in freestanding Wasm).
 *
 * @path: filesystem path.
 * @mode: open mode string.
 * Returns NULL.
 */
FILE *
fopen(const char *path, const char *mode)
{
    (void)path;
    (void)mode;
    return NULL;
}

/*
 * fread — read items from @stream (returns 0 in freestanding Wasm).
 *
 * @ptr:    destination buffer.
 * @size:   element byte size.
 * @nmemb:  element count.
 * @stream: input FILE stream.
 * Returns 0u.
 */
size_t
fread(void *ptr, size_t size, size_t nmemb, FILE *stream)
{
    (void)ptr;
    (void)size;
    (void)nmemb;
    (void)stream;
    return 0u;
}

/*
 * fwrite — append @nmemb items of @size bytes from @ptr into @stream.
 *
 * @ptr:    source buffer.
 * @size:   element byte size.
 * @nmemb:  element count.
 * @stream: target memory FILE sink.
 * Returns @nmemb on success, or 0u if @ptr or @stream is NULL.
 */
size_t
fwrite(const void *ptr, size_t size, size_t nmemb, FILE *stream)
{
    const unsigned char *p = (const unsigned char *)ptr;
    size_t               tot = size * nmemb;

    if (p == NULL || stream == NULL) return 0u;
    for (size_t i = 0u; i < tot; i++) (void)fputc(p[i], stream);
    return nmemb;
}

/*
 * fclose — close @stream (no-op for memory-backed FILE).
 *
 * @stream: target FILE stream.
 * Returns 0.
 */
int
fclose(FILE *stream)
{
    (void)stream;
    return 0;
}

/*
 * sc_ws — return non-zero when @c is ASCII whitespace.
 *
 * @c: byte to classify.
 * Returns 1 if whitespace, 0 otherwise.
 */
static int
sc_ws(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r'
        || c == '\v' || c == '\f';
}

/*
 * sc_dig — convert ASCII digit @c in @base to [0, @base), or -1 if invalid.
 *
 * @c:    character to parse.
 * @base: numeric radix (8, 10, or 16).
 * Returns digit value or -1.
 */
static int
sc_dig(char c, uint32_t base)
{
    int v = -1;

    if (c >= '0' && c <= '9') v = c - '0';
    else if (c >= 'a' && c <= 'f') v = 10 + (c - 'a');
    else if (c >= 'A' && c <= 'F') v = 10 + (c - 'A');
    return (v >= 0 && (uint32_t)v < base) ? v : -1;
}

/*
 * sc_set_has — check whether @c matches a `[...]` scanset pattern.
 *
 * @pat: pointer to first character inside `[` (after optional `^`).
 * @len: byte length of scanset body before closing `]`.
 * @neg: non-zero when scanset was negated with `^`.
 * @c:   candidate input character.
 * Returns 1 if @c belongs to the scanset, 0 otherwise.
 */
static int
sc_set_has(const char *pat, size_t len, int neg, char c)
{
    int hit = 0;

    for (size_t i = 0u; i < len; i++) {
        if (i + 2u < len && pat[i + 1u] == '-') {
            unsigned char lo = (unsigned char)pat[i];
            unsigned char hi = (unsigned char)pat[i + 2u];
            unsigned char uc = (unsigned char)c;
            if (lo <= uc && uc <= hi) hit = 1;
            i += 2u;
        } else if (pat[i] == c) {
            hit = 1;
        }
    }
    return neg ? !hit : hit;
}

/*
 * vsscanf — scan formatted fields from @str into variadic arguments @ap.
 *
 * @str: NUL-terminated input string.
 * @fmt: scanf format string.
 * @ap:  variadic output pointer list.
 * Returns count of assigned fields, or EOF on early input exhaustion.
 */
int
vsscanf(const char *str, const char *fmt, va_list ap)
{
    size_t si = 0u, fi = 0u;
    int    got = 0;

    if (str == NULL || fmt == NULL) return EOF;
    while (fmt[fi] != '\0') {
        int sup = 0, wid = 0, lng = 0;

        if (sc_ws(fmt[fi])) {
            while (sc_ws(fmt[fi])) fi++;
            while (sc_ws(str[si])) si++;
            continue;
        }
        if (fmt[fi] != '%') {
            if (str[si] != fmt[fi]) return (got == 0 && str[si] == '\0') ? EOF : got;
            si++;
            fi++;
            continue;
        }
        fi++;
        if (fmt[fi] == '%') {
            if (str[si] != '%') return got;
            si++;
            fi++;
            continue;
        }
        if (fmt[fi] == '*') { sup = 1; fi++; }
        while (fmt[fi] >= '0' && fmt[fi] <= '9') {
            wid = wid * 10 + (fmt[fi] - '0');
            fi++;
        }
        while (fmt[fi] == 'l' || fmt[fi] == 'z' || fmt[fi] == 'h') {
            if (fmt[fi] == 'l') lng++;
            if (fmt[fi] == 'z') lng = 1;
            fi++;
        }
        if (fmt[fi] == '[') {
            int    neg = 0;
            size_t ps, plen, n = 0u;
            char  *out = sup ? NULL : va_arg(ap, char *);

            fi++;
            if (fmt[fi] == '^') { neg = 1; fi++; }
            ps = fi;
            if (fmt[fi] == ']') fi++;
            while (fmt[fi] != '\0' && fmt[fi] != ']') fi++;
            plen = fi - ps;
            if (fmt[fi] == ']') fi++;
            while (str[si] != '\0' && (wid == 0 || (int)n < wid)
                   && sc_set_has(fmt + ps, plen, neg, str[si])) {
                if (out != NULL) out[n] = str[si];
                si++;
                n++;
            }
            if (n == 0u) return (got == 0 && str[si] == '\0') ? EOF : got;
            if (out != NULL) { out[n] = '\0'; got++; }
            continue;
        }
        if (fmt[fi] == 'c') {
            int   cnt = (wid == 0) ? 1 : wid;
            char *out = sup ? NULL : va_arg(ap, char *);
            for (int k = 0; k < cnt; k++) {
                if (str[si] == '\0') return (got == 0 && k == 0) ? EOF : got;
                if (out != NULL) out[k] = str[si];
                si++;
            }
            if (out != NULL) got++;
            fi++;
            continue;
        }
        while (sc_ws(str[si])) si++;
        if (str[si] == '\0') return (got == 0) ? EOF : got;
        if (fmt[fi] == 's') {
            size_t n = 0u;
            char  *out = sup ? NULL : va_arg(ap, char *);
            while (str[si] != '\0' && !sc_ws(str[si]) && (wid == 0 || (int)n < wid)) {
                if (out != NULL) out[n] = str[si];
                si++;
                n++;
            }
            if (n == 0u) return got;
            if (out != NULL) { out[n] = '\0'; got++; }
            fi++;
            continue;
        }
        if (fmt[fi] == 'd' || fmt[fi] == 'i' || fmt[fi] == 'u'
            || fmt[fi] == 'x' || fmt[fi] == 'X' || fmt[fi] == 'o') {
            uint32_t base = (fmt[fi] == 'x' || fmt[fi] == 'X') ? 16u
                          : (fmt[fi] == 'o') ? 8u
                          : (fmt[fi] == 'i') ? 0u : 10u;
            int      neg = 0, used = 0, dg;
            uint64_t val = 0u;
            size_t   lim = (wid > 0) ? (si + (size_t)wid) : ~(size_t)0u;

            if (si < lim && (str[si] == '+' || str[si] == '-')) {
                neg = (str[si] == '-');
                si++;
            }
            if ((base == 0u || base == 16u) && si + 1u < lim
                && str[si] == '0' && (str[si + 1u] == 'x' || str[si + 1u] == 'X')) {
                if (si + 2u < lim && sc_dig(str[si + 2u], 16u) >= 0) {
                    base = 16u;
                    si += 2u;
                } else if (base == 0u) {
                    base = 8u;
                }
            } else if (base == 0u) {
                base = (str[si] == '0') ? 8u : 10u;
            }
            while (si < lim && (dg = sc_dig(str[si], base)) >= 0) {
                val = val * base + (uint64_t)dg;
                si++;
                used = 1;
            }
            if (!used) return got;
            if (neg) val = 0ull - val;
            if (!sup) {
                if (fmt[fi] == 'd' || fmt[fi] == 'i') {
                    if (lng >= 2) *va_arg(ap, long long *) = (long long)val;
                    else if (lng == 1) *va_arg(ap, long *) = (long)val;
                    else *va_arg(ap, int *) = (int)val;
                } else {
                    if (lng >= 2) *va_arg(ap, unsigned long long *) = (unsigned long long)val;
                    else if (lng == 1) *va_arg(ap, unsigned long *) = (unsigned long)val;
                    else *va_arg(ap, unsigned int *) = (unsigned int)val;
                }
                got++;
            }
            fi++;
            continue;
        }
        return got;
    }
    return got;
}

/*
 * sscanf — scan formatted fields from @str into variadic output pointers.
 *
 * @str: NUL-terminated input string.
 * @fmt: scanf format string.
 * Returns count of assigned fields, or EOF on early input exhaustion.
 */
int
sscanf(const char *str, const char *fmt, ...)
{
    va_list ap;
    int     n;

    va_start(ap, fmt);
    n = vsscanf(str, fmt, ap);
    va_end(ap);
    return n;
}

/* ---- Compiler-rt 128-bit integer multiply helper for wasm32 ---- */

/*
 * __multi3 — compute 128-bit product of (alo, ahi) * (blo, bhi) for wasm32 ABI.
 *
 * @res: two-element uint64_t destination array [lo, hi].
 * @alo: low 64 bits of first multiplicand.
 * @ahi: high 64 bits of first multiplicand.
 * @blo: low 64 bits of second multiplicand.
 * @bhi: high 64 bits of second multiplicand.
 */
void __multi3(uint64_t *res, uint64_t alo, uint64_t ahi, uint64_t blo,
              uint64_t bhi);
__attribute__((optnone))
void
__multi3(uint64_t *res, uint64_t alo, uint64_t ahi, uint64_t blo, uint64_t bhi)
{
    uint64_t a0 = alo & 0xFFFFFFFFull, a1 = alo >> 32;
    uint64_t b0 = blo & 0xFFFFFFFFull, b1 = blo >> 32;
    uint64_t p00 = a0 * b0;
    uint64_t p01 = a0 * b1;
    uint64_t p10 = a1 * b0;
    uint64_t p11 = a1 * b1;
    uint64_t mid = (p00 >> 32) + (p01 & 0xFFFFFFFFull) + (p10 & 0xFFFFFFFFull);
    uint64_t lo  = (p00 & 0xFFFFFFFFull) | (mid << 32);
    uint64_t hi  = p11 + (p01 >> 32) + (p10 >> 32) + (mid >> 32)
                 + alo * bhi + ahi * blo;

    res[0] = lo;
    res[1] = hi;
}

/* ---- Freestanding IEEE-754 elementary math ---- */

/* sqrt — principal square root of @x in binary64. @x: input operand. */
double sqrt(double x)      { return __builtin_sqrt(x); }
/* sqrtf — principal square root of @x in binary32. @x: input operand. */
float  sqrtf(float x)      { return __builtin_sqrtf(x); }
/* floor — largest integral double not greater than @x. @x: input operand. */
double floor(double x)     { return __builtin_floor(x); }
/* ceil — smallest integral double not less than @x. @x: input operand. */
double ceil(double x)      { return __builtin_ceil(x); }
/* trunc — integral double nearest to @x toward zero. @x: input operand. */
double trunc(double x)     { return __builtin_trunc(x); }
/* nearbyint — round @x to nearest even integral double. @x: input operand. */
double nearbyint(double x) { return __builtin_rint(x); }

/*
 * fmaf — compute (@x * @y) + @z with single binary32 rounding via binary64.
 *
 * @x: first factor.
 * @y: second factor.
 * @z: addend.
 * Returns fused float product-sum.
 */
float
fmaf(float x, float y, float z)
{
    return (float)((double)x * (double)y + (double)z);
}

/*
 * fma — compute (@x * @y) + @z with exact Dekker two-product rounding.
 *
 * @x: first factor.
 * @y: second factor.
 * @z: addend.
 * Returns fused double product-sum.
 */
double
fma(double x, double y, double z)
{
    /* Veltkamp split (2^27 + 1) + Dekker two-product for exact product head+tail */
    const double sp = 134217729.0;
    double cx = x * sp, cy = y * sp;
    double xh = cx - (cx - x), xl = x - xh;
    double yh = cy - (cy - y), yl = y - yh;
    double p  = x * y;
    double e  = ((xh * yh - p) + xh * yl + xl * yh) + xl * yl;
    double s  = p + z;
    double v  = s - p;
    double se = (p - (s - v)) + (z - v);

    if (p != p || z != z || (p - p) != 0.0) return x * y + z;
    return s + (e + se);
}

/*
 * ldexp — multiply @x by 2^@exp without intermediate overflow.
 *
 * @x:   floating-point significand.
 * @exp: base-2 exponent shift.
 * Returns @x * 2^@exp.
 */
double
ldexp(double x, int exp)
{
    union { uint64_t u; double d; } c;

    if (x == 0.0 || x != x) return x;
    if (exp >  2200) exp =  2200;
    if (exp < -2200) exp = -2200;
    while (exp > 1023)  { c.u = 2046ull << 52; x *= c.d; exp -= 1023; }
    while (exp < -1022) { c.u = 54ull   << 52; x *= c.d; exp += 969;  }
    c.u = (uint64_t)(exp + 1023) << 52;
    return x * c.d;
}

/*
 * log2 — compute base-2 logarithm of @x in binary64.
 *
 * @x: input operand.
 * Returns log2(@x), -inf at 0, or NaN for negative inputs.
 */
double
log2(double x)
{
    union { uint64_t u; double d; } c;
    int    e;
    double m, y, y2, s;

    if (x < 0.0 || x != x) return __builtin_nan("");
    if (x == 0.0)          return -__builtin_inf();
    c.d = x;
    if (((c.u >> 52) & 0x7FFull) == 0x7FFull) return x;
    e = 0;
    while (c.d < 1.0)  { c.d *= 2.0; e--; }
    while (c.d >= 2.0) { c.d *= 0.5; e++; }
    m = c.d;
    if (m > 1.4142135623730950488) { m *= 0.5; e++; }
    y  = (m - 1.0) / (m + 1.0);
    y2 = y * y;
    s  = 1.0 + y2 * (1.0 / 3.0 + y2 * (1.0 / 5.0 + y2 * (1.0 / 7.0
       + y2 * (1.0 / 9.0 + y2 * (1.0 / 11.0 + y2 * (1.0 / 13.0))))));
    return (double)e + 2.88539008177792681472 * y * s;
}

/* log2f — compute base-2 logarithm of @x in binary32. @x: input operand. */
float log2f(float x) { return (float)log2((double)x); }

/*
 * exp2 — compute base-2 exponential 2^@x in binary64.
 *
 * @x: exponent operand.
 * Returns 2^@x.
 */
double
exp2(double x)
{
    int    k;
    double r, ln2, z, p;

    if (x != x) return x;
    if (x >  1024.0) return __builtin_inf();
    if (x < -1075.0) return 0.0;
    k   = (int)__builtin_rint(x);
    r   = x - (double)k;
    ln2 = 0.69314718055994530942;
    z   = r * ln2;
    p   = 1.0 + z * (1.0 + z * (0.5 + z * (1.0 / 6.0 + z * (1.0 / 24.0
        + z * (1.0 / 120.0 + z * (1.0 / 720.0 + z * (1.0 / 5040.0
        + z * (1.0 / 40320.0 + z * (1.0 / 362880.0)))))))));
    return ldexp(p, k);
}

/* exp2f — compute base-2 exponential 2^@x in binary32. @x: exponent operand. */
float exp2f(float x) { return (float)exp2((double)x); }

/*
 * trig_red — reduce @x modulo pi/2 into quadrant @q and remainder in [-pi/4, pi/4].
 *
 * @x: angle in radians.
 * @q: out quadrant index modulo 4.
 * Returns reduced angle r in [-pi/4, pi/4].
 */
static double
trig_red(double x, int *q)
{
    const double inv_hp = 0.63661977236758134308;
    const double hp_hi  = 1.57079632679489655800;
    const double hp_lo  = 6.12323399573676603587e-17;
    double       fn     = __builtin_rint(x * inv_hp);
    int64_t      n      = (int64_t)fn;

    *q = (int)(n & 3ll);
    return (x - fn * hp_hi) - fn * hp_lo;
}

/*
 * sin_poly — evaluate minimax/Taylor polynomial for sin(r) on |r| <= pi/4.
 *
 * @r: reduced angle in radians.
 * Returns sin(@r).
 */
static double
sin_poly(double r)
{
    double r2 = r * r;

    return r * (1.0 - r2 * (1.0 / 6.0 - r2 * (1.0 / 120.0
             - r2 * (1.0 / 5040.0 - r2 * (1.0 / 362880.0
             - r2 * (1.0 / 39916800.0))))));
}

/*
 * cos_poly — evaluate minimax/Taylor polynomial for cos(r) on |r| <= pi/4.
 *
 * @r: reduced angle in radians.
 * Returns cos(@r).
 */
static double
cos_poly(double r)
{
    double r2 = r * r;

    return 1.0 - r2 * (0.5 - r2 * (1.0 / 24.0 - r2 * (1.0 / 720.0
             - r2 * (1.0 / 40320.0 - r2 * (1.0 / 3628800.0)))));
}

/*
 * sin — compute trigonometric sine of @x radians in binary64.
 *
 * @x: angle in radians.
 * Returns sin(@x).
 */
double
sin(double x)
{
    int    q;
    double r, v;

    if (x != x || (x - x) != 0.0) return __builtin_nan("");
    r = trig_red(x, &q);
    v = ((q & 1) == 0) ? sin_poly(r) : cos_poly(r);
    return ((q & 2) != 0) ? -v : v;
}

/* sinf — compute trigonometric sine of @x radians in binary32. @x: angle. */
float sinf(float x) { return (float)sin((double)x); }

/*
 * cos — compute trigonometric cosine of @x radians in binary64.
 *
 * @x: angle in radians.
 * Returns cos(@x).
 */
double
cos(double x)
{
    int    q;
    double r, v;

    if (x != x || (x - x) != 0.0) return __builtin_nan("");
    r = trig_red(x, &q);
    v = ((q & 1) == 0) ? cos_poly(r) : -sin_poly(r);
    return ((q & 2) != 0) ? -v : v;
}

/* cosf — compute trigonometric cosine of @x radians in binary32. @x: angle. */
float cosf(float x) { return (float)cos((double)x); }

/*
 * tanh — compute hyperbolic tangent of @x in binary64.
 *
 * @x: input operand.
 * Returns tanh(@x) in [-1, 1].
 */
double
tanh(double x)
{
    double a, e2;

    if (x != x) return x;
    a = (x < 0.0) ? -x : x;
    if (a > 20.0) return (x < 0.0) ? -1.0 : 1.0;
    if (a < 1e-8) return x;
    e2 = exp2(2.0 * a * 1.44269504088896340736);
    a  = (e2 - 1.0) / (e2 + 1.0);
    return (x < 0.0) ? -a : a;
}

/* tanhf — compute hyperbolic tangent of @x in binary32. @x: input operand. */
float tanhf(float x) { return (float)tanh((double)x); }

/*
 * stdio.h — memory-buffer-backed freestanding stdio for Latimer WebAssembly.
 *
 * Every FILE stream writes into a caller-supplied static byte slice with zero
 * heap allocation and zero host filesystem syscalls.
 *
 * (c) 2026 Zane Hambly.
 */

#ifndef LT_WASM_STDIO_H
#define LT_WASM_STDIO_H

#include <stddef.h>
#include <stdarg.h>

#define EOF (-1)

/*
 * FILE — bounded in-memory byte sink for formatted output streams.
 *
 * @buf: destination character buffer.
 * @cap: capacity of @buf in bytes.
 * @len: total bytes written (clamped to @cap - 1 when NUL-terminating).
 */
typedef struct {
    char  *buf;
    size_t cap;
    size_t len;
} FILE;

extern FILE *stdout;
extern FILE *stderr;

/*
 * vsnprintf — format a va_list into bounded buffer @str of capacity @size.
 *
 * @str:  destination buffer (may be NULL when @size is 0).
 * @size: buffer capacity including terminating NUL.
 * @fmt:  printf-style format string.
 * @ap:   variadic argument cursor.
 * Returns the number of characters that would have been written (excluding NUL).
 */
int vsnprintf(char *str, size_t size, const char *fmt, va_list ap);

/*
 * snprintf — format variadic arguments into bounded buffer @str.
 *
 * @str:  destination buffer.
 * @size: buffer capacity including terminating NUL.
 * @fmt:  printf-style format string.
 * Returns total character count (excluding NUL).
 */
int snprintf(char *str, size_t size, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));

/*
 * fprintf — format variadic arguments into memory-backed stream @stream.
 *
 * @stream: target memory FILE sink.
 * @fmt:    printf-style format string.
 * Returns number of characters appended.
 */
int fprintf(FILE *stream, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));

/*
 * printf — format variadic arguments into the default stdout sink.
 *
 * @fmt: printf-style format string.
 * Returns number of characters appended.
 */
int printf(const char *fmt, ...)
    __attribute__((format(printf, 1, 2)));

/*
 * fputc — append a single byte @c to memory-backed stream @stream.
 *
 * @c:      character byte to write.
 * @stream: target memory FILE sink.
 * Returns (unsigned char)@c on success, or EOF if @stream is NULL.
 */
int fputc(int c, FILE *stream);

/*
 * fputs — append NUL-terminated string @s to memory-backed stream @stream.
 *
 * @s:      NUL-terminated string to write.
 * @stream: target memory FILE sink.
 * Returns non-negative count on success, or EOF if invalid.
 */
int fputs(const char *s, FILE *stream);

/*
 * fflush — flush stream @stream (no-op for in-memory sinks).
 *
 * @stream: target memory FILE sink (or NULL).
 * Returns 0.
 */
int fflush(FILE *stream);

/*
 * fopen — stubbed file open (always returns NULL in freestanding Wasm).
 *
 * @path: file path string.
 * @mode: open mode string.
 * Returns NULL.
 */
FILE *fopen(const char *path, const char *mode);

/*
 * fread — stubbed file read (returns 0 in freestanding Wasm).
 *
 * @ptr:    destination buffer.
 * @size:   element byte size.
 * @nmemb:  element count.
 * @stream: source stream.
 * Returns 0.
 */
size_t fread(void *ptr, size_t size, size_t nmemb, FILE *stream);

/*
 * fwrite — append @size * @nmemb raw bytes from @ptr into @stream.
 *
 * @ptr:    source byte buffer.
 * @size:   element byte size.
 * @nmemb:  element count.
 * @stream: target memory FILE sink.
 * Returns number of elements written.
 */
size_t fwrite(const void *ptr, size_t size, size_t nmemb, FILE *stream);

/*
 * fclose — close stream @stream (returns 0 in freestanding Wasm).
 *
 * @stream: stream handle.
 * Returns 0.
 */
int fclose(FILE *stream);

/*
 * vsscanf — scan formatted fields from NUL-terminated @str using @ap.
 *
 * @str: NUL-terminated input string.
 * @fmt: scanf-style format specification.
 * @ap:  variadic destination pointer cursor.
 * Returns count of assigned input items, or EOF if input ends before first match.
 */
int vsscanf(const char *str, const char *fmt, va_list ap);

/*
 * sscanf — scan formatted fields from NUL-terminated @str.
 *
 * @str: NUL-terminated input string.
 * @fmt: scanf-style format specification.
 * Returns count of assigned input items, or EOF on early failure.
 */
int sscanf(const char *str, const char *fmt, ...)
    __attribute__((format(scanf, 2, 3)));

#endif /* LT_WASM_STDIO_H */

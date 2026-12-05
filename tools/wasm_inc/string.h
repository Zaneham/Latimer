/*
 * string.h — freestanding WebAssembly string and memory declarations.
 *
 * (c) 2026 Zane Hambly.
 */

#ifndef LT_WASM_STRING_H
#define LT_WASM_STRING_H

#include <stddef.h>

/*
 * memcpy — copy @n bytes from non-overlapping @src to @dst.
 *
 * @dst: destination byte buffer.
 * @src: source byte buffer.
 * @n:   number of bytes to copy.
 * Returns @dst.
 */
void *memcpy(void *dst, const void *src, size_t n);

/*
 * memmove — copy @n bytes from potentially overlapping @src to @dst.
 *
 * @dst: destination byte buffer.
 * @src: source byte buffer.
 * @n:   number of bytes to copy.
 * Returns @dst.
 */
void *memmove(void *dst, const void *src, size_t n);

/*
 * memset — fill @n bytes at @dst with unsigned byte @c.
 *
 * @dst: destination byte buffer.
 * @c:   fill byte value (converted to unsigned char).
 * @n:   number of bytes to write.
 * Returns @dst.
 */
void *memset(void *dst, int c, size_t n);

/*
 * memcmp — lexicographically compare @n unsigned bytes at @a and @b.
 *
 * @a: first byte buffer.
 * @b: second byte buffer.
 * @n: number of bytes to compare.
 * Returns <0, 0, or >0 according to the first differing byte.
 */
int memcmp(const void *a, const void *b, size_t n);

/*
 * memchr — locate first occurrence of byte @c in the first @n bytes of @s.
 *
 * @s: byte buffer to scan.
 * @c: byte value to locate (converted to unsigned char).
 * @n: maximum number of bytes to inspect.
 * Returns pointer to matching byte in @s, or NULL if absent.
 */
void *memchr(const void *s, int c, size_t n);

/*
 * strlen — compute byte length of NUL-terminated string @s.
 *
 * @s: NUL-terminated input string.
 * Returns number of bytes preceding the terminating NUL.
 */
size_t strlen(const char *s);

/*
 * strcmp — compare NUL-terminated strings @a and @b.
 *
 * @a: first NUL-terminated string.
 * @b: second NUL-terminated string.
 * Returns <0, 0, or >0 according to unsigned char order.
 */
int strcmp(const char *a, const char *b);

/*
 * strncmp — compare at most @n bytes of NUL-terminated strings @a and @b.
 *
 * @a: first NUL-terminated string.
 * @b: second NUL-terminated string.
 * @n: maximum number of bytes to inspect.
 * Returns <0, 0, or >0 according to unsigned char order.
 */
int strncmp(const char *a, const char *b, size_t n);

/*
 * strchr — locate first occurrence of byte @c in NUL-terminated string @s.
 *
 * @s: NUL-terminated string to scan.
 * @c: character value to locate (including '\0').
 * Returns pointer to matching character in @s, or NULL if absent.
 */
char *strchr(const char *s, int c);

/*
 * strstr — locate first occurrence of substring @nd in string @hay.
 *
 * @hay: NUL-terminated haystack string.
 * @nd:  NUL-terminated needle substring.
 * Returns pointer to start of match in @hay, or NULL if absent.
 */
char *strstr(const char *hay, const char *nd);

#endif /* LT_WASM_STRING_H */

/*
 * stdlib.h — minimal freestanding WebAssembly stdlib declarations.
 *
 * (c) 2026 Zane Hambly.
 */

#ifndef LT_WASM_STDLIB_H
#define LT_WASM_STDLIB_H

#include <stddef.h>

/*
 * getenv — query host environment variable (always NULL in freestanding Wasm).
 *
 * @name: NUL-terminated variable name.
 * Returns NULL; in-memory configuration uses lt_cfset() and lt_cfput().
 */
char *getenv(const char *name);

/*
 * abort — terminate execution immediately via WebAssembly trap.
 */
void abort(void) __attribute__((noreturn));

#endif /* LT_WASM_STDLIB_H */

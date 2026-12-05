/*
 * assert.h — freestanding WebAssembly assertion header for Latimer.
 *
 * (c) 2026 Zane Hambly.
 */

#ifndef LT_WASM_ASSERT_H
#define LT_WASM_ASSERT_H

/*
 * __lt_wasm_assert_fail — record a failed assertion and trap the Wasm module.
 *
 * @expr: stringified assertion expression that evaluated to zero.
 * @file: source file path where the assertion failed.
 * @line: 1-based source line number where the assertion failed.
 */
void __lt_wasm_assert_fail(const char *expr, const char *file, int line)
    __attribute__((noreturn));

#ifdef NDEBUG
#define assert(e) ((void)0)
#else
#define assert(e) ((e) ? (void)0 : __lt_wasm_assert_fail(#e, __FILE__, __LINE__))
#endif

#endif /* LT_WASM_ASSERT_H */

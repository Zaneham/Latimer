/*
 * time.h — minimal freestanding WebAssembly time declarations.
 *
 * (c) 2026 Zane Hambly.
 */

#ifndef LT_WASM_TIME_H
#define LT_WASM_TIME_H

#include <stddef.h>
#include <stdint.h>

typedef int64_t time_t;
typedef int64_t clock_t;

#define CLOCKS_PER_SEC ((clock_t)1000000)

/*
 * struct tm — calendar time components used by lt_abd timestamp formatting.
 *
 * @tm_sec:   seconds after the minute [0, 60].
 * @tm_min:   minutes after the hour [0, 59].
 * @tm_hour:  hours since midnight [0, 23].
 * @tm_mday:  day of the month [1, 31].
 * @tm_mon:   months since January [0, 11].
 * @tm_year:  years since 1900.
 * @tm_wday:  days since Sunday [0, 6].
 * @tm_yday:  days since January 1 [0, 365].
 * @tm_isdst: daylight saving time flag.
 */
struct tm {
    int tm_sec;
    int tm_min;
    int tm_hour;
    int tm_mday;
    int tm_mon;
    int tm_year;
    int tm_wday;
    int tm_yday;
    int tm_isdst;
};

/*
 * time — return current epoch timestamp (returns -1 in freestanding Wasm).
 *
 * @tloc: optional destination pointer for the returned time_t.
 * Returns (time_t)-1 so callers deterministically mark unknown wall time.
 */
time_t time(time_t *tloc);

/*
 * localtime — convert epoch timestamp to calendar time (NULL when unavailable).
 *
 * @timer: pointer to epoch timestamp.
 * Returns NULL in freestanding Wasm.
 */
struct tm *localtime(const time_t *timer);

/*
 * clock — return processor clock ticks elapsed (0 in freestanding Wasm).
 *
 * Returns 0.
 */
clock_t clock(void);

#endif /* LT_WASM_TIME_H */

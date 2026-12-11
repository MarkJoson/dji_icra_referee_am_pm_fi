#ifndef TEST_AM_COMMON_H
#define TEST_AM_COMMON_H

/*
 * Shared harness for the AM unit tests.
 *
 * Every test_am_*.c file registers its cases in the "am_tests" linker
 * section and contributes a weak main().  This lets the same files be built
 * both ways required by the project:
 *   - CMake creates one executable per tests/unit/test_*.c (the file's own
 *     weak main runs that file's cases);
 *   - the flat gcc verification command links all test_am_*.c together (one
 *     weak main survives and runs every registered case).
 */

#include <stdio.h>

static inline int am_test_check(int cond, const char *name)
{
    if (!cond) {
        printf("FAIL: %s\n", name);
    }
    return cond ? 0 : 1;
}

typedef struct am_test_case {
    const char *name;
    int (*fn)(void);
} am_test_case_t;

#define AM_TEST_CASE(fn)                                                     \
    static int fn(void);                                                     \
    static const am_test_case_t fn##_am_case                                 \
        __attribute__((used, section("am_tests"))) = {#fn, fn};              \
    static int fn(void)

extern const am_test_case_t __start_am_tests[];
extern const am_test_case_t __stop_am_tests[];

__attribute__((weak)) int main(void)
{
    const am_test_case_t *tc;
    unsigned cases = 0u;
    int fails = 0;

    for (tc = __start_am_tests; tc < __stop_am_tests; ++tc) {
        fails += tc->fn();
        ++cases;
    }
    printf("am tests: %u cases, %s\n", cases, (fails == 0) ? "PASS" : "FAIL");
    return (fails == 0) ? 0 : 1;
}

#endif /* TEST_AM_COMMON_H */

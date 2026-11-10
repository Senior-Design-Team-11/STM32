#ifndef UNIT_H
#define UNIT_H

/*
 * Minimal unit-test helpers for the laptop test build. No dependencies.
 *
 *   static void test_something(void) {
 *       CHECK(x > 0);
 *       CHECK_EQ_INT(count, 3);
 *       CHECK_NEAR(freq_hz, 2133.0, 1.0);
 *   }
 *
 *   int main(void) {
 *       RUN(test_something);
 *       return UNIT_SUMMARY();
 *   }
 *
 * A failed check prints file:line and keeps going, so one run shows every
 * failure. The program exits non-zero if any check failed, which CTest
 * reports as a failed test.
 */

#include <math.h>
#include <stdio.h>

static int unit_checks_run;
static int unit_checks_failed;

#define CHECK(cond)                                                              \
    do {                                                                         \
        unit_checks_run++;                                                       \
        if (!(cond)) {                                                           \
            unit_checks_failed++;                                                \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
        }                                                                        \
    } while (0)

#define CHECK_EQ_INT(actual, expected)                                           \
    do {                                                                         \
        long long a_ = (long long)(actual), e_ = (long long)(expected);          \
        unit_checks_run++;                                                       \
        if (a_ != e_) {                                                          \
            unit_checks_failed++;                                                \
            fprintf(stderr, "%s:%d: %s == %lld, expected %lld\n",                \
                    __FILE__, __LINE__, #actual, a_, e_);                        \
        }                                                                        \
    } while (0)

#define CHECK_NEAR(actual, expected, tol)                                        \
    do {                                                                         \
        double a_ = (double)(actual), e_ = (double)(expected), t_ = (double)(tol); \
        unit_checks_run++;                                                       \
        if (!(fabs(a_ - e_) <= t_)) {                                            \
            unit_checks_failed++;                                                \
            fprintf(stderr, "%s:%d: %s == %g, expected %g +/- %g\n",             \
                    __FILE__, __LINE__, #actual, a_, e_, t_);                    \
        }                                                                        \
    } while (0)

#define RUN(test_fn)                                                             \
    do {                                                                         \
        int before_ = unit_checks_failed;                                        \
        test_fn();                                                               \
        printf("%s  %s\n", unit_checks_failed == before_ ? "pass" : "FAIL", #test_fn); \
    } while (0)

#define UNIT_SUMMARY()                                                           \
    (printf("%d checks, %d failed\n", unit_checks_run, unit_checks_failed),      \
     unit_checks_failed == 0 ? 0 : 1)

#endif /* UNIT_H */

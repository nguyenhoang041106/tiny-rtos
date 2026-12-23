/* Minimal test macros shared by the host tests. */
#ifndef CHECK_H
#define CHECK_H

#include <stdio.h>
#include <string.h>

extern int check_failures;
extern int check_count;

#define CHECK(cond)                                                          \
    do {                                                                     \
        check_count++;                                                       \
        if (!(cond)) {                                                       \
            check_failures++;                                                \
            printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);         \
        }                                                                    \
    } while (0)

#define CHECK_EQ(a, b)                                                       \
    do {                                                                     \
        long long a_ = (long long)(a);                                       \
        long long b_ = (long long)(b);                                       \
        check_count++;                                                       \
        if (a_ != b_) {                                                      \
            check_failures++;                                                \
            printf("  FAIL %s:%d: %s == %s (%lld vs %lld)\n", __FILE__,      \
                   __LINE__, #a, #b, a_, b_);                                \
        }                                                                    \
    } while (0)

#define RUN(test)                                                            \
    do {                                                                     \
        printf("%s\n", #test);                                               \
        test();                                                              \
    } while (0)

#define CHECK_SUMMARY()                                                      \
    (printf("%d checks, %d failures\n", check_count, check_failures),         \
     check_failures != 0)

#endif

/* The expected strings come from the C library's snprintf, not from us. */
#include <stdint.h>
#include <limits.h>
#include "check.h"
#include "format.h"

int check_failures, check_count;

#define SAME(...)                                                            \
    do {                                                                     \
        char ours[64], theirs[64];                                           \
        int a = fmt_snprintf(ours, sizeof ours, __VA_ARGS__);                \
        int b = snprintf(theirs, sizeof theirs, __VA_ARGS__);                \
        CHECK_EQ(a, b);                                                      \
        check_count++;                                                       \
        if (strcmp(ours, theirs) != 0) {                                     \
            check_failures++;                                                \
            printf("  FAIL line %d: '%s' vs '%s'\n", __LINE__, ours, theirs);\
        }                                                                    \
    } while (0)

static void matches_snprintf(void)
{
    SAME("plain");
    SAME("%d %d %d", 0, -1, 123456);
    SAME("%d %d", INT_MIN, INT_MAX);
    SAME("%u %u", 0u, UINT_MAX);
    SAME("%x %X", 0xdeadbeefu, 0xabcu);
    SAME("%08x|%4d|%-4d|%04d", 0x1au, -7, -7, -7);
    SAME("[%s] [%8s] [%-8s]", "abc", "abc", "abc");
    SAME("%c%c 100%%", 'o', 'k');
    SAME("%lu %ld", 4000000000ul, -5l);
    SAME("%2s|%1d", "long", 12345);
}

static void truncates_like_snprintf(void)
{
    char ours[5], theirs[5];
    int a = fmt_snprintf(ours, sizeof ours, "%s-%d", "hello", 42);
    int b = snprintf(theirs, sizeof theirs, "%s-%d", "hello", 42);
    CHECK_EQ(a, b);
    CHECK(strcmp(ours, theirs) == 0);
    CHECK_EQ(fmt_snprintf(NULL, 0, "abc"), 3);
}

int main(void)
{
    RUN(matches_snprintf);
    RUN(truncates_like_snprintf);
    return CHECK_SUMMARY();
}

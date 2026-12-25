/*
 * test.h - minimal unit test helpers for the host tests
 */
#ifndef TESTS_TEST_H
#define TESTS_TEST_H

#include <stdio.h>
#include <string.h>

extern int g_checks;
extern int g_failures;

#define CHECK(cond)                                                              \
    do                                                                           \
    {                                                                            \
        g_checks++;                                                              \
        if (!(cond))                                                             \
        {                                                                        \
            g_failures++;                                                        \
            printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);             \
        }                                                                        \
    } while (0)

#define CHECK_INT(actual, expected)                                              \
    do                                                                           \
    {                                                                            \
        long a_ = (long) (actual);                                               \
        long e_ = (long) (expected);                                             \
        g_checks++;                                                              \
        if (a_ != e_)                                                            \
        {                                                                        \
            g_failures++;                                                        \
            printf("  FAIL %s:%d  %s = %ld, expected %ld\n", __FILE__, __LINE__, \
                   #actual, a_, e_);                                             \
        }                                                                        \
    } while (0)

#define CHECK_STR(actual, expected)                                              \
    do                                                                           \
    {                                                                            \
        g_checks++;                                                              \
        if (0 != strcmp((actual), (expected)))                                   \
        {                                                                        \
            g_failures++;                                                        \
            printf("  FAIL %s:%d  got \"%s\", expected \"%s\"\n", __FILE__,      \
                   __LINE__, (actual), (expected));                              \
        }                                                                        \
    } while (0)

#define TEST_MAIN_BEGIN(name)                                                    \
    int g_checks;                                                                \
    int g_failures;                                                              \
    int main (void)                                                              \
    {                                                                            \
        printf("%s\n", name);

#define TEST_MAIN_END                                                            \
        printf("  %d checks, %d failures\n", g_checks, g_failures);              \
        return (0 == g_failures) ? 0 : 1;                                        \
    }

#endif

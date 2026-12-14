#pragma once
#include <cstdio>

extern int g_testsRun;
extern int g_testsFailed;

#define TEST_RUN(fn)                                                       \
    do                                                                     \
    {                                                                      \
        ++g_testsRun;                                                      \
        const int before = g_testsFailed;                                  \
        std::printf("[ RUN ] %s\n", #fn);                                  \
        std::fflush(stdout);                                               \
        fn();                                                              \
        std::printf(before == g_testsFailed ? "[ OK  ] %s\n" : "[FAIL ] %s\n", #fn); \
        std::fflush(stdout);                                               \
    } while (0)

#define CHECK(cond)                                                        \
    do                                                                     \
    {                                                                      \
        if (!(cond))                                                       \
        {                                                                  \
            ++g_testsFailed;                                               \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
            std::fflush(stdout);                                           \
        }                                                                  \
    } while (0)

#define CHECK_EQ(a, b)                                                     \
    do                                                                     \
    {                                                                      \
        const auto va = (a);                                               \
        const auto vb = (b);                                               \
        if (!(va == vb))                                                   \
        {                                                                  \
            ++g_testsFailed;                                               \
            std::printf("  FAIL %s:%d: %s == %s\n", __FILE__, __LINE__, #a, #b); \
            std::fflush(stdout);                                           \
        }                                                                  \
    } while (0)

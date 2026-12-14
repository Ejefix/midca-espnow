#pragma once

#include "sdkconfig.h"

/*
 * ESP-NOW debug log.
 *
 * In debug builds (CONFIG_COMPILER_OPTIMIZATION_DEBUG) it prints to the console
 * and flushes the buffer immediately; in release builds (COMPILER_OPTIMIZATION_LEVEL_RELEASE,
 * SIZE, PERF, NONE) it is empty: all calls compile to no-ops and the console stays silent.
 *
 * Use it for all debug messages instead of printf.
 */
#if defined(CONFIG_COMPILER_OPTIMIZATION_DEBUG)
#include <cstdio>
#define ESPNOW_LOGF(...)          \
    do                            \
    {                             \
        std::printf(__VA_ARGS__); \
        std::fflush(stdout);      \
    } while (0)
#else
#define ESPNOW_LOGF(...) ((void)0)
#endif

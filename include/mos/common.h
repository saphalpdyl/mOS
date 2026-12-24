/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_COMMON_H
#define MOS_COMMON_H

#include <stddef.h>
#include <stdint.h>

#define MLIB_CACHE_LINE_SIZE 64
#define MLIB_FRAME_MAX_SIZE  256

typedef uint32_t mlib_frame_handle_t;
typedef struct mlib_node const *mlib_node_handle_t;
typedef struct mlib_rte *mlib_rte_handle_t;

#define MLIB_RTE_HANDLE_NONE   NULL
#define MLIB_FRAME_HANDLE_NONE 0 /* == mlib_frame_pool_IDX_INVALID */

#define __mos_always_inline inline __attribute__((__always_inline__))

#define __mos_likely(x)	  __builtin_expect(!!(x), 1)
#define __mos_unlikely(x) __builtin_expect(!!(x), 0)

#define __mos_cacheline_boundary(x) \
	__attribute__((aligned(MLIB_CACHE_LINE_SIZE))) uint8_t _clb##x[0]

#define __mos_packed __attribute__((packed))

#ifdef __Unikraft__
#include <uk/assert.h>
#define MOS_ASSERT(x) UK_ASSERT(x)
#else
#include <assert.h>
#define MOS_ASSERT(x) assert(x)
#endif

/* Monotonic time in ns */
#ifdef __Unikraft__
#include <uk/plat/time.h>
#define MOS_TIME_NOW_NS() ((uint64_t)ukplat_monotonic_clock())
#else
#include <time.h>
static inline uint64_t mos_time_now_ns(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

#define MOS_TIME_NOW_NS() mos_time_now_ns()
#endif

#define MOS_TIME_AFTER_MS(start_ns, after_ms) (start_ns + (after_ms * 1000000ULL))
#define MOS_TIME_NOW_AFTER_MS(after_ms)	      MOS_TIME_AFTER_MS(MOS_TIME_NOW_NS(), after_ms)

#endif // MOS_COMMON_H

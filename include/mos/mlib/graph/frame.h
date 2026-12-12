/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_FRAME_H
#define MOS_FRAME_H

#include <stddef.h>
#include <stdint.h>

#include "mos/common.h"
#include "mos/mlib/core/pool.h"

struct mlib_frame {
	uint32_t count;
	// Leaving 60B hole for metadata in the future

	__attribute__((aligned(MLIB_CACHE_LINE_SIZE))) uint32_t bufs[MLIB_FRAME_MAX_SIZE];
};

_Static_assert((offsetof(struct mlib_frame, bufs) % MLIB_CACHE_LINE_SIZE) == 0,
	       "bufs array must start and fit in a cache line");
_Static_assert(offsetof(struct mlib_frame, bufs) == MLIB_CACHE_LINE_SIZE,
	       "bufs array must start in the second cache line");

/* Frames per worker: open output frames plus up to MLIB_FIFO_MAX pending */
#define MLIB_FRAME_POOL_N 1024

/* Index 0 is reserved (MLIB_FRAME_HANDLE_NONE); a new frame has count == 0 */
MLIB_POOL_DECLARE(mlib_frame_pool, struct mlib_frame, MLIB_POOL_IDX_INVALID);

#endif // MOS_FRAME_H

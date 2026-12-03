/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_LKR_H
#define MOS_LKR_H

#include <stdint.h>

#include "mos/lib/core/pool.h"

#define MNET_FIB_LKO_MAX_N 8096

#define MNET_FIB_LKO_ADJ	    0x1
#define MNET_FIB_LKO_LOCALSID	    0x2
#define MNET_FIB_LKO_LOCALSID_DECAP 0x8
#define MNET_FIB_LKO_DROP	    0x3
#define MNET_FIB_LKO_LB		    0x4
#define MNET_FIB_LKO_GLEAN	    0x5
#define MNET_FIB_LKO_LOCAL	    0x6
#define MNET_FIB_LKO_SR_POLICY	    0x7

/* Lookup object; similar to next-hop in linux */
struct mnet_fib_lko {
	uint32_t index;
	uint32_t next_type;
};

MLIB_POOL_DECLARE(mnet_fib_lko_pool, struct mnet_fib_lko, MLIB_POOL_IDX_INVALID)

#endif // MOS_LKR_H

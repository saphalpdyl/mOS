/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_LKR_H
#define MOS_LKR_H

#include <stdint.h>

#include "mos/lib/core/pool.h"

#define MNET_FIB_LKO_ADJ  0x1
#define MNET_FIB_LKO_SID  0x2
#define MNET_FIB_LKO_DROP 0x3
#define MNET_FIB_LKO_LB	  0x4

/* Lookup object; similar to next-hop in linux */
struct mnet_fib_lko {
	uint32_t index;
	uint32_t next_node;
	uint32_t next_type;
};

MLIB_POOL_DECLARE(mnet_fib_lko_pool, struct mnet_fib_lko);

#endif // MOS_LKR_H

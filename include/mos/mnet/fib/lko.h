/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_LKR_H
#define MOS_LKR_H

#include <stdint.h>

#include "mos/mlib/core/pool.h"

#define MNET_FIB_LKO_MAX_N 131072

typedef enum {
	MNET_FIB_LKO_DROP,
	MNET_FIB_LKO_ADJ,
	MNET_FIB_LKO_LOCALSID,
	MNET_FIB_LKO_LB,
	MNET_FIB_LKO_GLEAN,
	MNET_FIB_LKO_LOCAL,
	MNET_FIB_LKO_SR_POLICY,
	MNET_FIB_LKO_LOCALSID_DECAP,

	MNET_FIB_LKO_N_TYPES,
} mnet_fib_lko_type;

/* Lookup object; similar to next-hop in linux */
struct mnet_fib_lko {
	uint32_t index;
	uint16_t next_type;
};

MLIB_POOL_DECLARE(mnet_fib_lko_pool, struct mnet_fib_lko, MLIB_POOL_IDX_INVALID)

#endif // MOS_LKR_H

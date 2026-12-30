/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_LKR_H
#define MOS_LKR_H

#include <stdint.h>

#include "mos/mlib/core/table.h"

#define MNET_FIB_LKO_MAX_N 131072

/* The top RES_N slots belong to mOS itself; mapi refuses them to users */
#define MNET_FIB_LKO_RES_N     64
#define MNET_FIB_LKO_RES_FIRST (MNET_FIB_LKO_MAX_N - MNET_FIB_LKO_RES_N)

#define MNET_FIB_LKO_RES_LOCAL (MNET_FIB_LKO_MAX_N - 1)

typedef enum {
	MNET_FIB_LKO_DROP,
	MNET_FIB_LKO_ADJ,
	MNET_FIB_LKO_LOCALSID,
	MNET_FIB_LKO_LB,
	MNET_FIB_LKO_GLEAN,
	MNET_FIB_LKO_LOCAL,
	MNET_FIB_LKO_SR_POLICY,
	MNET_FIB_LKO_LOCALSID_DECAP,
	MNET_FIB_LKO_TUN,

	MNET_FIB_LKO_N_TYPES,
} mnet_fib_lko_type;

/* Lookup object; similar to next-hop in linux */
struct __attribute__((aligned(8))) mnet_fib_lko {
	uint32_t index;
	uint16_t next_type;
};

_Static_assert(sizeof(struct mnet_fib_lko) <= 8,
	       "LKOs replace is handled through atomic store which requires it to be <= 8 bytes");

MLIB_GLT_DECLARE(mnet_fib_lko_table, mnet_fib_lko, MNET_FIB_LKO_MAX_N, MLIB_GLT_TYPE_ATOMIC)

#endif // MOS_LKR_H

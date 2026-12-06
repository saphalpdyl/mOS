/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_ADJ_H
#define MOS_ADJ_H

#include "mos/mlib/core/pool.h"
#include "mos/mnet/ethernet/ethernet.h"
#include "mos/mnet/ethernet/mac.h"
#include "mos/mnet/fib/lko.h"

#define MNET_FIB_ADJ_MAX_N 1024

struct __attribute__((aligned(32))) mnet_fib_adj {
	uint32_t parent_lko;
	mnet_ether_mac_t dst_mac;
	struct mnet_ethernet_header rewrite;

	uint32_t ref_count;
	uint32_t tx_if;
};

_Static_assert(sizeof(struct mnet_fib_adj) == 32, "");

MLIB_POOL_DECLARE(mnet_fib_adj_pool, struct mnet_fib_adj, MLIB_POOL_IDX_INVALID)

#endif // MOS_ADJ_H

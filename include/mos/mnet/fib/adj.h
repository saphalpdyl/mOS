/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_ADJ_H
#define MOS_ADJ_H

#include "mos/mlib/core/table.h"
#include "mos/mnet/ethernet/ethernet.h"
#include "mos/mnet/ethernet/mac.h"
#include "mos/mnet/fib/lko.h"

#define MNET_FIB_ADJ_MAX_N 1024

/* The top RES_N slots belong to mOS itself (e.g. ND-learned neighbours); mapi refuses them
 * to users */
#define MNET_FIB_ADJ_RES_N     128
#define MNET_FIB_ADJ_RES_FIRST (MNET_FIB_ADJ_MAX_N - MNET_FIB_ADJ_RES_N)

struct __attribute__((aligned(32))) mnet_fib_adj {
	uint32_t parent_lko;
	mnet_ether_mac_t dst_mac;
	struct mnet_ethernet_header rewrite;

	uint32_t tx_if;
};

_Static_assert(sizeof(struct mnet_fib_adj) == 32, "");

MLIB_GLT_DECLARE(mnet_fib_adj_table, mnet_fib_adj, MNET_FIB_ADJ_MAX_N, MLIB_GLT_TYPE_DBL_BUFFER)

#endif // MOS_ADJ_H

/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/lib/core/buffer.h"
#include "mos/lib/core/buffer_pool.h"
#include "mos/lib/core/log.h"
#include "mos/lib/graph/frame.h"
#include "mos/lib/graph/node.h"
#include "mos/lib/graph/worker.h"
#include "mos/net/ethernet/ethernet.h"
#include "mos/net/fib/hash.h"
#include "mos/net/ip6/ip6.h"
#include "mos/net/ip6/ip6_hdr.h"
#include "mos/net/scratch/scratch.h"

static uint32_t process_frame(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle,
			      mlib_frame_handle_t frame_handle)
{
	(void)worker;
	(void)this_node_rte_handle;
	(void)frame_handle;

	return 0;
}

int init(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle)
{
	(void)worker;
	(void)this_node_rte_handle;

	return 0;
}

int deinit(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle)
{
	(void)worker;
	(void)this_node_rte_handle;

	return 0;
}

MLIB_NODE_REGISTER(ip6_lookup) = {
	.name = "ip6-lookup",
	.type = MLIB_NODE_TYPE_INTERNAL,
	.init = init,
	.deinit = deinit,
	.process_frame = process_frame,
};
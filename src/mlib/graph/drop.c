/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include <stdio.h>

#include "mos/mlib/core/buffer_pool.h"
#include "mos/mlib/core/log.h"
#include "mos/mlib/graph/frame.h"
#include "mos/mlib/graph/node.h"
#include "mos/mlib/graph/worker.h"

static uint32_t drop_process_frame(struct mlib_worker *, mlib_rte_handle_t, mlib_frame_handle_t);

MLIB_NODE_REGISTER(drop) = {
	.name = "drop",
	.type = MLIB_NODE_TYPE_INTERNAL,
	.process_frame = drop_process_frame,
};

/* BENCH: read and reset once a second by main */
uint64_t mos_bench_drop_pkts;

static uint32_t drop_process_frame(struct mlib_worker *worker,
				   mlib_rte_handle_t this_node_rte_handle,
				   mlib_frame_handle_t frame_handle)
{
	(void)this_node_rte_handle;

	const struct mlib_frame *frame = mlib_frame_pool_get(worker->frame_pool, frame_handle);
	mos_bench_drop_pkts += frame->count;
	int failures = mlib_pool_free_batch(worker->pool, frame->bufs, frame->count);

	if (failures > 0)
		MLIB_LOG_ERR("at least one of pool_free failed: %d failures", failures);

	return frame->count;
}

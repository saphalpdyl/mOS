/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include <string.h>

#include "mos/config.h"
#include "mos/mlib/core/buffer_pool.h"
#include "mos/mlib/graph/frame.h"
#include "mos/mlib/graph/worker.h"

#include "test_common.h"

TEST(test_graph_run_once_with_send)
{
	struct mlib_pool pool;
	int res = mlib_pool_init(&pool, MLIB_POOL_N);

	CHECK(res == 0);
	CHECK(pool.n_free == MLIB_POOL_N);

	struct mos_config config = {0};

	struct mlib_frame_pool frame_pool;
	CHECK(mlib_frame_pool_init(&frame_pool, MLIB_FRAME_POOL_N) == 0);

	struct mlib_worker worker;
	res = mlib_worker_init(&worker, &pool, &config, &frame_pool, NULL);

	CHECK(res == 0);

	mlib_worker_run_once(&worker);
	CHECK(worker.n_rtes > 0);

	for (uint32_t rte_idx = 0; rte_idx < worker.n_rtes; rte_idx++) {
		struct mlib_rte *rte = &worker.rtes[rte_idx];
		const struct mlib_node *node = mlib_get_node(rte->this_node_reg);

		if (strcmp(node->name, "drop") == 0)
			CHECK(rte->counter_calls == 2);

		if (strcmp(node->name, "send") == 0)
			CHECK(rte->counter_calls == 1);

		CHECK(rte->counter_packets == 290);
	}

	CHECK(pool.n_free == MLIB_POOL_N);
	CHECK(worker_pending_entries_count(&worker.pending_entries) == 0);

	CHECK(frame_pool.n_free == MLIB_FRAME_POOL_N);

	mlib_worker_free(&worker);
	mlib_frame_pool_destroy(&frame_pool);
	mlib_pool_destroy(&pool);
}
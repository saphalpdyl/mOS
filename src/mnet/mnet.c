/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/mnet/mnet.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "mos/common.h"
#include "mos/mlib/core/buffer_pool.h"
#include "mos/mlib/core/log.h"
#include "mos/mlib/graph/worker.h"
#include "mos/mnet/fib/adj.h"
#include "mos/mnet/fib/lko.h"
#include "mos/mnet/fib/lpm.h"
#include "mos/mnet/interface.h"
#include "mos/mnet/scratch/scratch.h"
#include "mos/mnet/srv6/seg6.h"

static void clear_interfaces(struct mnet_interface_table *table)
{
	for (uint32_t ifindex = 0; ifindex < MNET_MAX_INTERFACES; ifindex++)
		mnet_interface_table_clear(table, ifindex);
}

static void free_tables(struct mnet_fib_lko_table *lko_table, struct mnet_fib_adj_table *adj_table,
			struct mnet_interface_table *iface_table,
			struct mnet_fib_lpm_hash_table *hash_table,
			struct mnet_fib_seg6_local_table *seg6_local_table,
			struct mnet_fib_seg6_encap_table *seg6_encap_table)
{
	free(lko_table);
	free(adj_table);
	if (iface_table) {
		clear_interfaces(iface_table);
		free(iface_table);
	}
	if (hash_table) {
		mnet_fib_lpm_hash_table_free(hash_table);
		free(hash_table);
	}
	free(seg6_local_table);
	free(seg6_encap_table);
}

/* Zeroed and cache-line aligned; calloc only guarantees 16 B alignment */
static void *alloc_table(size_t size)
{
	size = (size + MLIB_CACHE_LINE_SIZE - 1) & ~((size_t)MLIB_CACHE_LINE_SIZE - 1);
	void *table = aligned_alloc(MLIB_CACHE_LINE_SIZE, size);
	if (table)
		memset(table, 0, size);
	return table;
}

/* Empty tables; mapi fills them in PRE_PASS */
static int init(struct mlib_worker *worker)
{
	struct mnet_fib_lko_table *lko_table = alloc_table(sizeof(*lko_table));
	struct mnet_fib_adj_table *adj_table = alloc_table(sizeof(*adj_table));
	struct mnet_interface_table *iface_table = alloc_table(sizeof(*iface_table));
	struct mnet_fib_seg6_local_table *seg6_local_table = alloc_table(sizeof(*seg6_local_table));
	struct mnet_fib_seg6_encap_table *seg6_encap_table = alloc_table(sizeof(*seg6_encap_table));
	/* 64B-aligned struct; sizeof is already a multiple of 64 */
	struct mnet_fib_lpm_hash_table *hash_table =
		aligned_alloc(MLIB_CACHE_LINE_SIZE, sizeof(*hash_table));

	int res = -ENOMEM;
	if (!lko_table || !adj_table || !iface_table || !hash_table || !seg6_local_table ||
	    !seg6_encap_table) {
		/* The hash table's free() needs it zeroed */
		if (hash_table)
			memset(hash_table, 0, sizeof(*hash_table));
		goto fail;
	}

	if ((res = mnet_fib_lpm_hash_table_init(hash_table)) != 0)
		goto fail;

	worker->modules[MNET_WM_LKO_TABLE] = lko_table;
	worker->modules[MNET_WM_ADJ_TABLE] = adj_table;
	worker->modules[MNET_WM_ROUTE_TABLE] = hash_table;
	worker->modules[MNET_WM_IFACE_TABLE] = iface_table;
	worker->modules[MNET_WM_SEG6_LOCAL_TABLE] = seg6_local_table;
	worker->modules[MNET_WM_SEG6_ENCAP_TABLE] = seg6_encap_table;

	return 0;

fail:
	MLIB_LOG_ERR("failed to init mnet");
	free_tables(lko_table, adj_table, iface_table, hash_table, seg6_local_table, seg6_encap_table);
	return res;
}

static int deinit(struct mlib_worker *worker)
{
	struct mnet_fib_lko_table *lko_table = worker->modules[MNET_WM_LKO_TABLE];
	struct mnet_fib_adj_table *adj_table = worker->modules[MNET_WM_ADJ_TABLE];
	struct mnet_fib_lpm_hash_table *route_table = worker->modules[MNET_WM_ROUTE_TABLE];
	struct mnet_interface_table *iface_table = worker->modules[MNET_WM_IFACE_TABLE];
	struct mnet_fib_seg6_local_table *seg6_local_table = worker->modules[MNET_WM_SEG6_LOCAL_TABLE];
	struct mnet_fib_seg6_encap_table *seg6_encap_table =
		worker->modules[MNET_WM_SEG6_ENCAP_TABLE];

	free_tables(lko_table, adj_table, iface_table, route_table, seg6_local_table, seg6_encap_table);
	return 0;
}

static int set_pool_scratch(struct mlib_worker *worker)
{
	if (!worker->pool) {
		MLIB_LOG_ERR("worker pool is not allocated");
		return -EINVAL;
	}

	/* adj_idx and lko_idx consider 0 as a value, pool stores this template and copy's it when
	 * initing a buffer*/
	struct mnet_scratch *scr = malloc(MLIB_BUF_SCRATCH_SIZE);
	memset(scr, 0, sizeof(struct mnet_scratch));
	scr->adj_idx = mnet_fib_adj_table_IDX_INVALID;
	scr->seg6_idx = mnet_fib_seg6_local_table_IDX_INVALID;
	worker->pool->scratch_tmpl = scr;

	return 0;
}

MLIB_WORKER_INIT_FUNCTION(mnet_scratch_template_set) = {
	.name = "mnet_scratch_template_set",
	.init = set_pool_scratch,
	.hook = MLIB_WORKER_INIT_HOOK_PRE_PASS,
};

MLIB_WORKER_INIT_FUNCTION(mnet) = {
	.init = init,
	.name = "mnet_init",
	.hook = MLIB_WORKER_INIT_HOOK_PRE_PASS_EARLY,
};

MLIB_WORKER_INIT_FUNCTION(mnet_deinit) = {
	.init = deinit,
	.name = "mnet_deinit",
	.hook = MLIB_WORKER_DEINIT_HOOK_POST_FREE,
};
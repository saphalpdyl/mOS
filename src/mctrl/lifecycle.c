/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/mctrl/lifecycle.h"

#include <stdlib.h>

#include "mos/common.h"
#include "mos/mnet/fib/adj.h"
#include "mos/mnet/fib/lpm.h"
#include "mos/mnet/interface.h"
#include "mos/mnet/mnet.h"
#include "mos/mnet/srv6/seg6.h"

void clear_interfaces(struct mnet_interface_table *table)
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

int mctrl_lifecycle_init(struct mctrl_glts_store *glts_store)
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

	glts_store->modules[MNET_WM_LKO_TABLE] = lko_table;
	glts_store->modules[MNET_WM_ADJ_TABLE] = adj_table;
	glts_store->modules[MNET_WM_ROUTE_TABLE] = hash_table;
	glts_store->modules[MNET_WM_IFACE_TABLE] = iface_table;
	glts_store->modules[MNET_WM_SEG6_LOCAL_TABLE] = seg6_local_table;
	glts_store->modules[MNET_WM_SEG6_ENCAP_TABLE] = seg6_encap_table;

	return 0;

fail:
	MLIB_LOG_ERR("failed to init mnet");
	free_tables(lko_table, adj_table, iface_table, hash_table, seg6_local_table,
		    seg6_encap_table);
	return res;
}

int mctrl_lifecycle_deinit(struct mctrl_glts_store *glts_store)
{
	struct mnet_fib_lko_table *lko_table = glts_store->modules[MNET_WM_LKO_TABLE];
	struct mnet_fib_adj_table *adj_table = glts_store->modules[MNET_WM_ADJ_TABLE];
	struct mnet_fib_lpm_hash_table *route_table = glts_store->modules[MNET_WM_ROUTE_TABLE];
	struct mnet_interface_table *iface_table = glts_store->modules[MNET_WM_IFACE_TABLE];
	struct mnet_fib_seg6_local_table *seg6_local_table =
		glts_store->modules[MNET_WM_SEG6_LOCAL_TABLE];
	struct mnet_fib_seg6_encap_table *seg6_encap_table =
		glts_store->modules[MNET_WM_SEG6_ENCAP_TABLE];

	free_tables(lko_table, adj_table, iface_table, route_table, seg6_local_table,
		    seg6_encap_table);
	return 0;
}

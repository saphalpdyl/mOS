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
#include "mos/net/fib/hash.h"
#include "mos/net/fib/lko.h"
#include "mos/net/fib/lpm.h"
#include "mos/net/ip6/ip6.h"
#include "mos/net/ip6/ip6_hdr.h"
#include "mos/net/mnet.h"
#include "mos/net/scratch/scratch.h"

enum {
	NODE_NEXT_DROP,
	NODE_NEXT_IP6_REWRITE,
	NODE_NEXT_SEG6_LOCAL,
	NODE_NEXT_SEG6_LOCAL_DECAP,
	NODE_NEXT_SEG6_ENCAP,
	NODE_NEXT_ICMP,
};

static __mos_always_inline struct mnet_fib_lpm_hash_table *
get_route_table(struct mlib_worker *worker)
{
	return worker->modules[MNET_WM_ROUTE_TABLE];
}

static __mos_always_inline int mnet_fib_lookup(struct mnet_fib_lpm_hash_table *route_table,
					       struct mnet_fib_lko_pool *lko_pool,
					       uint16_t nexts[256], size_t i,
					       struct mnet_scratch *scratch,
					       struct mnet_ip6_header *ip6_hdr, uint32_t lko_idx)
{
	for (int j = 0; j < route_table->active_prefix->n_active_prefixes; j++) {

		uint64_t meta = mnet_fib_lpm_gen_meta(
			scratch->fib_idx, route_table->active_prefix->active_prefixes[j]);

		uint64_t hi, lo;
		mnet_ip6_mask(&hi, &lo, ip6_hdr->da,
			      route_table->active_prefix->active_prefixes[j]);

		uint32_t key = mnet_fib_hash_gen(MNET_FIB_HASH_SEED, meta, hi, lo);

		mnet_fib_lpm_search_in_bucket(route_table, &lko_idx, key, meta, hi, lo);

		/* No match continue*/
		if (lko_idx == mnet_fib_lko_pool_IDX_INVALID) {
			continue;
		}

		struct mnet_fib_lko *lko = mnet_fib_lko_pool_get(lko_pool, lko_idx);
		if (__mos_unlikely(!lko)) {
			MLIB_LOG_DEBUG("err: got lko_idx in ip6-lookup, but lko is missing?");
			nexts[i] = NODE_NEXT_DROP;
			return -EINVAL;
		}

		/* Check if not for local, decrement guard on hop limit; ICMP if 1 or 0 */
		if (__mos_unlikely(lko->next_type != MNET_FIB_LKO_LOCAL &&
				   ip6_hdr->hop_limit <= 1)) {
			/* TODO: Replace with ICMP write */
			nexts[i] = NODE_NEXT_DROP;
			return 0;
		}

		switch (lko->next_type) {
		case MNET_FIB_LKO_ADJ:
			scratch->adj_idx = lko->index;
			nexts[i] = NODE_NEXT_IP6_REWRITE;
			return 0;
		case MNET_FIB_LKO_LOCAL:
		case MNET_FIB_LKO_DROP:
		case MNET_FIB_LKO_GLEAN:
		case MNET_FIB_LKO_LB:
		case MNET_FIB_LKO_LOCALSID:
			scratch->seg6_idx = lko->index;
			nexts[i] = NODE_NEXT_SEG6_LOCAL;
			return 0;
		case MNET_FIB_LKO_LOCALSID_DECAP:
			scratch->seg6_idx = lko->index;
			nexts[i] = NODE_NEXT_SEG6_LOCAL_DECAP;
			return 0;
		case MNET_FIB_LKO_SR_POLICY:
			scratch->seg6_idx = lko->index;
			nexts[i] = NODE_NEXT_SEG6_ENCAP;
			return 0;
		default:
			MLIB_LOG_DEBUG("err: got unsupported lko object: %d", lko->next_type);
			nexts[i] = NODE_NEXT_DROP;
			return 0;
		}
	}

	return -ENOENT;
}
static uint32_t process_frame(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle,
			      mlib_frame_handle_t frame_handle)
{
	struct mlib_frame *frame = mlib_get_frame(frame_handle);

	struct mnet_fib_lpm_hash_table *route_table = get_route_table(worker);
	struct mnet_fib_lko_pool *lko_pool = worker->modules[MNET_WM_LKO_TABLE];

	uint16_t nexts[MLIB_FRAME_MAX_SIZE];
#ifndef NDEBUG
	if (!route_table) {
		MLIB_LOG_ERR("route table is missing");
		mlib_frame_free(&frame);
		return 0;
	}
#endif

	for (size_t i = 0; i < frame->count; i++) {
		struct mlib_buffer *buf = mlib_pool_get_buffer(worker->pool, frame->bufs[i]);
		struct mnet_scratch *scratch = mlib_buffer_get_scratch(buf);
		struct mnet_ip6_header *ip6_hdr = mlib_buffer_get_data(buf);

		uint32_t lko_idx = 0;

		int res =
			mnet_fib_lookup(route_table, lko_pool, nexts, i, scratch, ip6_hdr, lko_idx);
		if (res == 0) {
			continue;
		}

		/* ENOENT means no match found; later send it through default gateway */
		nexts[i] = NODE_NEXT_DROP;
	}

	return mlib_worker_node_send_to_nexts(worker, this_node_rte_handle, frame->bufs, nexts,
					      frame->count);
}

static int init(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle)
{
	(void)this_node_rte_handle;

	struct mnet_fib_lpm_hash_table *route_table = get_route_table(worker);
	if (!route_table) {
		MLIB_LOG_ERR("route table is missing");
		return 0;
	}

	return 0;
}

static int deinit(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle)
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
	.nexts = {[NODE_NEXT_DROP] = "drop",
		  [NODE_NEXT_IP6_REWRITE] = "ip6-rewrite",
		  [NODE_NEXT_SEG6_LOCAL] = "seg6-local",
		  [NODE_NEXT_SEG6_LOCAL_DECAP] = "seg6-local-decap",
		  [NODE_NEXT_SEG6_ENCAP] = "seg6-encap"},
};
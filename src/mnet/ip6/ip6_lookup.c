/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/mlib/core/buffer.h"
#include "mos/mlib/core/buffer_pool.h"
#include "mos/mlib/core/log.h"
#include "mos/mlib/core/probe.h"
#include "mos/mlib/graph/frame.h"
#include "mos/mlib/graph/node.h"
#include "mos/mlib/graph/worker.h"
#include "mos/mnet/fib/hash.h"
#include "mos/mnet/fib/lko.h"
#include "mos/mnet/fib/lpm.h"
#include "mos/mnet/ip6/icmp6.h"
#include "mos/mnet/ip6/ip6_hdr.h"
#include "mos/mnet/mnet.h"
#include "mos/mnet/scratch/scratch.h"

enum {
	NODE_NEXT_DROP,
	NODE_NEXT_IP6_REWRITE,
	NODE_NEXT_SEG6_LOCAL,
	NODE_NEXT_SEG6_LOCAL_DECAP,
	NODE_NEXT_SEG6_ENCAP,
	NODE_NEXT_IP6_LOCAL,
	NODE_NEXT_ICMP_REWRITE,
	NODE_NEXT_IP6_TUN_REWRITE,
};

static __mos_always_inline struct mnet_fib_lpm_hash_table *
get_route_table(struct mlib_worker *worker)
{
	return worker->modules[MNET_WM_ROUTE_TABLE];
}

static const uint32_t mnet_lko_to_next[] = {
	[MNET_FIB_LKO_ADJ] = NODE_NEXT_IP6_REWRITE,
	[MNET_FIB_LKO_LOCAL] = NODE_NEXT_IP6_LOCAL,
	[MNET_FIB_LKO_DROP] = NODE_NEXT_DROP,
	[MNET_FIB_LKO_GLEAN] = NODE_NEXT_DROP,
	[MNET_FIB_LKO_LB] = NODE_NEXT_DROP,
	[MNET_FIB_LKO_LOCALSID] = NODE_NEXT_SEG6_LOCAL,
	[MNET_FIB_LKO_LOCALSID_DECAP] = NODE_NEXT_SEG6_LOCAL_DECAP,
	[MNET_FIB_LKO_SR_POLICY] = NODE_NEXT_SEG6_ENCAP,
	[MNET_FIB_LKO_TUN] = NODE_NEXT_IP6_TUN_REWRITE,
};

static __mos_always_inline void mnet_process_pkt_group(struct mlib_worker *worker,
						       struct mnet_fib_lpm_hash_table *route_table,
						       struct mlib_frame *frame,
						       struct mnet_fib_lko_table *lko_table,
						       uint16_t *nexts, int pos, int n)
{
	struct mlib_buffer *buf[MNET_FIB_LOOKUP_WIDTH];

	/* Derived from buf or independent i.e. only [i] not [pos + i] for access */
	struct mnet_ip6_header *hdrs[MNET_FIB_LOOKUP_WIDTH];
	uint32_t fib_idx[MNET_FIB_LOOKUP_WIDTH];
	uint32_t lko_idx[MNET_FIB_LOOKUP_WIDTH];

	for (int i = 0; i < n; i++) {
		buf[i] = mlib_pool_get_buffer(worker->pool, frame->bufs[pos + i]);
		hdrs[i] = (struct mnet_ip6_header *)mlib_buffer_get_data(buf[i]);
		fib_idx[i] = ((struct mnet_scratch *)buf[i]->scratch)->fib_idx;
	}

	mnet_fib_lookup_xn(route_table, fib_idx, hdrs, lko_idx, n);

	for (int i = 0; i < n; i++) {
		if (lko_idx[i] == mnet_fib_lko_table_IDX_INVALID) {
			struct mnet_scratch *scratch = (void *)buf[i]->scratch;
			scratch->icmp.type = MNET_ICMP6_TYPE_DST_UNREACHABLE;
			nexts[pos + i] = NODE_NEXT_ICMP_REWRITE;
			continue;
		}

		struct mnet_fib_lko lko;
		int res = mnet_fib_lko_table_get(lko_table, lko_idx[i], &lko);
		if (__mos_unlikely(res != 0)) {
			MLIB_LOG_DEBUG("err: route points at an unset lko %u, got err=%d",
				       lko_idx[i], res);
			nexts[pos + i] = NODE_NEXT_DROP;
			continue;
		}

		if (lko.next_type != MNET_FIB_LKO_LOCAL && hdrs[i]->hop_limit <= 1) {
			MLIB_LOG_DEBUG("err: non-local ip6 packet with hop limit <= 1");
			nexts[pos + i] = NODE_NEXT_ICMP_REWRITE;
			((struct mnet_scratch *)buf[i]->scratch)->icmp.type =
				MNET_ICMP6_TYPE_TIME_EXCD;
			continue;
		}

		MOS_ASSERT(lko.next_type < MNET_FIB_LKO_N_TYPES);

		((struct mnet_scratch *)buf[i]->scratch)->obj_idx = lko.index;
		nexts[pos + i] = mnet_lko_to_next[lko.next_type];
	}
}

static uint32_t process_frame(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle,
			      mlib_frame_handle_t frame_handle)
{
	struct mlib_frame *frame = mlib_frame_pool_get(worker->frame_pool, frame_handle);

	struct mnet_fib_lpm_hash_table *route_table = get_route_table(worker);
	struct mnet_fib_lko_table *lko_table = worker->modules[MNET_WM_LKO_TABLE];

	uint16_t nexts[MLIB_FRAME_MAX_SIZE];
	MOS_ASSERT(route_table != NULL);
	MOS_ASSERT(lko_table != NULL);

	int n_left = (int)frame->count;
	int i = 0;

	while (n_left >= MNET_FIB_LOOKUP_WIDTH) {
		mnet_process_pkt_group(worker, route_table, frame, lko_table, nexts, i,
				       MNET_FIB_LOOKUP_WIDTH);

		i += MNET_FIB_LOOKUP_WIDTH;
		n_left -= MNET_FIB_LOOKUP_WIDTH;
	}

	while (n_left > 0) {
		mnet_process_pkt_group(worker, route_table, frame, lko_table, nexts, i, 1);

		i += 1;
		n_left -= 1;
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
	.nexts =
		{
			[NODE_NEXT_DROP] = "drop",
			[NODE_NEXT_IP6_REWRITE] = "ip6-rewrite",
			[NODE_NEXT_SEG6_LOCAL] = "seg6-local",
			[NODE_NEXT_SEG6_LOCAL_DECAP] = "seg6-local-decap",
			[NODE_NEXT_SEG6_ENCAP] = "seg6-encap",
			[NODE_NEXT_IP6_LOCAL] = "ip6-local",
			[NODE_NEXT_ICMP_REWRITE] = "ip6-icmp-rewrite",
			[NODE_NEXT_IP6_TUN_REWRITE] = "ip6-tun-rewrite",
		},
};
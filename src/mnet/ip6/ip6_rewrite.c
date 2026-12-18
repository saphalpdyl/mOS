/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include <stdint.h>
#include <stdlib.h>

#include "mos/common.h"
#include "mos/mlib/core/buffer_pool.h"
#include "mos/mlib/core/log.h"
#include "mos/mlib/core/probe.h"
#include "mos/mlib/graph/frame.h"
#include "mos/mlib/graph/node.h"
#include "mos/mlib/graph/worker.h"
#include "mos/mnet/fib/adj.h"
#include "mos/mnet/interface.h"
#include "mos/mnet/interface_tx.h"
#include "mos/mnet/ip6/ip6_hdr.h"
#include "mos/mnet/mnet.h"
#include "mos/mnet/scratch/scratch.h"

enum {
	NODE_NEXT_DROP,
	NODE_NEXT_PUNT,
	NODE_NEXT_ICMP,
};

struct ip6_rewrite_node_data {
	struct mnet_fib_adj_table *adj_table;
	struct mnet_interface_table *interface_table;
	struct tx_edge_map edge_map;
};

static __mos_always_inline struct ip6_rewrite_node_data *get_node_data(void *data)
{
	return data;
}

static uint32_t process_frame(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle,
			      mlib_frame_handle_t frame_handle)
{
	struct mlib_frame *frame = mlib_frame_pool_get(worker->frame_pool, frame_handle);
	struct mlib_rte *rte = mlib_get_rte(this_node_rte_handle);

	uint16_t nexts[MLIB_FRAME_MAX_SIZE];
	MLIB_PROBE_BEGIN(MLIB_PROBE_IPREWRITE);
	for (size_t i = 0; i < frame->count; i++) {
		struct mlib_buffer *buf = mlib_pool_get_buffer(worker->pool, frame->bufs[i]);
		struct mnet_ip6_header *ip6_hdr_ptr = mlib_buffer_get_data(buf);
		ip6_hdr_ptr->hop_limit--;

		struct mnet_scratch *scratch = mlib_buffer_get_scratch(buf);

		if (scratch->adj_idx == mnet_fib_adj_table_IDX_INVALID) {
			MLIB_LOG_WARN("buffer has no adj_idx, dropping...");
			nexts[i] = NODE_NEXT_DROP;
			continue;
		}

		struct mnet_fib_adj *adj = mnet_fib_adj_table_get(
			get_node_data(rte->data)->adj_table, scratch->adj_idx);

		if (__mos_unlikely(!adj)) {
			MLIB_LOG_DEBUG("err: adj_idx specified but no corresponding adj found");
			nexts[i] = NODE_NEXT_DROP;
			continue;
		}

		struct mnet_interface *iface = mnet_interface_table_get(
			get_node_data(rte->data)->interface_table, adj->tx_if);

		if (__mos_unlikely(!iface)) {
			MLIB_LOG_DEBUG("err: tx_if specified but no corresponding interface found");
			nexts[i] = NODE_NEXT_DROP;
			continue;
		}

#ifndef NDEBUG
		if (memcmp(adj->dst_mac, (mnet_ether_mac_t){0}, sizeof(mnet_ether_mac_t)) == 0) {
			MLIB_LOG_ERR("adj with dst_mac == 0 should never reach ip6-rewrite; it "
				     "should be gleaned");
			nexts[i] = NODE_NEXT_DROP;
			continue;
		}
#endif

		struct mnet_ethernet_header *hdr_ptr =
			mlib_buffer_prepend_bytes(buf, MNET_ETHER_HDR_SIZE);
		memcpy(hdr_ptr, &adj->rewrite, MNET_ETHER_HDR_SIZE);
		nexts[i] = tx_edge_map_get(&get_node_data(rte->data)->edge_map, adj->tx_if);
	}
	MLIB_PROBE_END(MLIB_PROBE_IPREWRITE, frame->count);

	return mlib_worker_node_send_to_nexts(worker, this_node_rte_handle, frame->bufs, nexts,
					      frame->count);
}

static int init(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle)
{
	struct ip6_rewrite_node_data *data = malloc(sizeof(struct ip6_rewrite_node_data));
	if (!data) {
		return -ENOMEM;
	}

	data->adj_table = worker->modules[MNET_WM_ADJ_TABLE];
	data->interface_table = worker->modules[MNET_WM_IFACE_TABLE];

	if (!data->adj_table) {
		MLIB_LOG_ERR("adj_table is null during init");
		free(data);
		return -EINVAL;
	}

	if (!data->interface_table) {
		MLIB_LOG_ERR("interface_table is null during init");
		free(data);
		return -EINVAL;
	}

	if (mnet_if_tx_edges_init(worker, this_node_rte_handle, &data->edge_map, NODE_NEXT_DROP) !=
	    0) {
		free(data);
		return -EINVAL;
	}

	struct mlib_rte *rte = mlib_get_rte(this_node_rte_handle);
	rte->data = data;

	return 0;
}

static int deinit(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle)
{
	(void)worker;
	struct mlib_rte *rte = mlib_get_rte(this_node_rte_handle);
	free(rte->data);

	return 0;
}

MLIB_NODE_REGISTER(ip6_rewrite) = {
	.name = "ip6-rewrite",
	.init = init,
	.deinit = deinit,
	.process_frame = process_frame,
	.nexts =
		{
			[NODE_NEXT_DROP] = "drop",
			[NODE_NEXT_PUNT] = "interface-tx@punt",
		},
	.type = MLIB_NODE_TYPE_INTERNAL,
};
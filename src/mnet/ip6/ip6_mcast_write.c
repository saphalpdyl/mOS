/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include <stdint.h>

#include "mos/mlib/core/buffer_pool.h"
#include "mos/mlib/core/pool.h"
#include "mos/mlib/graph/frame.h"
#include "mos/mlib/graph/node.h"
#include "mos/mlib/graph/worker.h"
#include "mos/mnet/control/punt.h"
#include "mos/mnet/fib/adj.h"
#include "mos/mnet/interface_tx.h"
#include "mos/mnet/ip6/icmp6.h"
#include "mos/mnet/ip6/ip6_neigh.h"
#include "mos/mnet/mnet.h"
#include "mos/mnet/scratch/scratch.h"

enum {
	NODE_NEXT_DROP,
};

struct ip6_tun_rewrite_node_data {
	struct mnet_interface_table *interface_table;
	struct tx_edge_map edge_map;
};

static __mos_always_inline struct ip6_tun_rewrite_node_data *get_node_data(void *data)
{
	return data;
}

static uint32_t process_frame(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle,
			      mlib_frame_handle_t frame_handle)
{
	struct mlib_frame *frame = mlib_frame_pool_get(worker->frame_pool, frame_handle);
	struct mlib_rte *rte = mlib_get_rte(this_node_rte_handle);
	uint16_t nexts[MLIB_FRAME_MAX_SIZE];

	for (size_t i = 0; i < frame->count; i++) {
		struct mlib_buffer *buf = mlib_pool_get_buffer(worker->pool, frame->bufs[i]);
		struct mnet_scratch *scratch = (struct mnet_scratch *)buf->scratch;
		struct mnet_ip6_header *ip6_hdr_ptr = mlib_buffer_get_data(buf);

		MOS_ASSERT(scratch->local_metadata.tx_if != IFINDEX_UNSET);
		MOS_ASSERT(scratch->local_metadata.tx_if < MNET_MAX_INTERFACES);

		struct mnet_interface *iface = mnet_interface_table_get(
			get_node_data(rte->data)->interface_table, scratch->local_metadata.tx_if);

		if (__mos_unlikely(!iface)) {
			MLIB_LOG_DEBUG("err: tx_if specified but no corresponding interface found");
			nexts[i] = NODE_NEXT_DROP;
			continue;
		}

		struct mnet_ethernet_header *hdr_ptr =
			mlib_buffer_prepend_bytes(buf, sizeof(struct mnet_ethernet_header));
		if (__mos_unlikely(!hdr_ptr)) {
			/* No headroom */
			nexts[i] = NODE_NEXT_DROP;
			continue;
		}

		// Prepare dst mac
		memcpy(&hdr_ptr->sa, iface->mac, sizeof(mnet_ether_mac_t));
		hdr_ptr->da[0] = 0x33;
		hdr_ptr->da[1] = 0x33;

		/* Low 32-bits 4 bytes of the ipv6 header */
		memcpy(&hdr_ptr->da[2], MNET_IP6_T_LOW_32_BITS(ip6_hdr_ptr->da), 4);
		hdr_ptr->ether_type = mos_htons(MNET_ETHER_TYPE_IP6);

		nexts[i] = tx_edge_map_get(&get_node_data(rte->data)->edge_map,
					   scratch->local_metadata.tx_if);
	}

	return mlib_worker_node_send_to_nexts(worker, this_node_rte_handle, frame->bufs, nexts,
					      frame->count);
}

static int init(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle)
{
	struct ip6_tun_rewrite_node_data *data = malloc(sizeof(struct ip6_tun_rewrite_node_data));
	if (!data) {
		return -ENOMEM;
	}

	data->interface_table = worker->modules[MNET_WM_IFACE_TABLE];

	MOS_ASSERT(data->interface_table != NULL);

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

/*
 * Writes the ethernet header based on tx_if for a multicast DA pkt by computing the dst MAC from it
 */
MLIB_NODE_REGISTER(ip6_mcast_write) = {
	.name = "ip6-mcast-write",
	.process_frame = process_frame,
	.deinit = deinit,
	.init = init,
	.type = MLIB_NODE_TYPE_INTERNAL,
	.nexts =
		{
			[NODE_NEXT_DROP] = "drop",
		},
};

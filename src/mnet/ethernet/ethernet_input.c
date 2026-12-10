/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include <stdint.h>

#include "mos/mlib/core/buffer.h"
#include "mos/mlib/core/buffer_pool.h"
#include "mos/mlib/core/log.h"
#include "mos/mlib/graph/frame.h"
#include "mos/mlib/graph/worker.h"
#include "mos/mnet/endian.h"
#include "mos/mnet/ethernet/ethernet.h"
#include "mos/mnet/interface.h"
#include "mos/mnet/mnet.h"
#include "mos/mnet/scratch/scratch.h"

enum {
	NODE_NEXT_DROP,
	NODE_NEXT_IP6_INPUT,
};

uint32_t process_frame(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle,
		       mlib_frame_handle_t frame_handle)
{
	(void)worker;
	(void)frame_handle;

	struct mlib_frame *frame = mlib_get_frame(frame_handle);
	uint16_t nexts[MLIB_FRAME_MAX_SIZE];

	for (size_t i = 0; i < frame->count; i++) {
		struct mlib_buffer *buf = mlib_pool_get_buffer(worker->pool, frame->bufs[i]);
		if (__mos_unlikely(buf->data_len < 14)) {
			MLIB_LOG_DEBUG("err: buffer's data length is less than 14 bytes");
			nexts[i] = NODE_NEXT_DROP;
			continue;
		}

		struct mnet_ethernet_header *ether_hdr = mlib_buffer_get_data(buf);
		struct mnet_scratch *scratch = mlib_buffer_get_scratch(buf);

		if (__mos_unlikely(buf->rx_if == IFINDEX_UNSET)) {
			nexts[i] = NODE_NEXT_DROP;
			continue;
		}

		struct mnet_interface_table *table = worker->modules[MNET_WM_IFACE_TABLE];

#ifndef NDEBUG
		if (__mos_unlikely(buf->rx_if >= table->n_interfaces)) {
			MLIB_LOG_ERR("rx_if should not be more than n_interfaces; rx node "
				     "is inserting the wrong if indexes");
			nexts[i] = NODE_NEXT_DROP;
			continue;
		}
#endif

		if (!mnet_ether_is_mac_equal(ether_hdr->da, table->ifaces[buf->rx_if].mac)) {
			// Frame is not for this router: drop it.
			if (mnet_ether_is_mac_broadcast(ether_hdr->da)) {
				scratch->l2_flag = MNET_L2_TYPE_BROADCAST;
			} else if (mnet_ether_is_mac_multicast(ether_hdr->da)) {
				scratch->l2_flag = MNET_L2_TYPE_MULTICAST;
			} else {
				nexts[i] = NODE_NEXT_DROP;
				continue;
			}

		} else {
			scratch->l2_flag = MNET_L2_TYPE_UNICAST;
		}

		switch (mos_ntohs(ether_hdr->ether_type)) {
		case MNET_ETHER_TYPE_IP4:
			MLIB_LOG_DEBUG("err: IPv4 is not supported");
			nexts[i] = NODE_NEXT_DROP;
			break;
		case MNET_ETHER_TYPE_ARP:
			MLIB_LOG_DEBUG("err: ARP is not supported");
			nexts[i] = NODE_NEXT_DROP;
			break;
		case MNET_ETHER_TYPE_IP6:
			nexts[i] = NODE_NEXT_IP6_INPUT;
			break;
		default:
			MLIB_LOG_DEBUG("err: unknown or unsupported ether type. dropping....");
			nexts[i] = NODE_NEXT_DROP;
			break;
		}

		if (mlib_buffer_strip_bytes(buf, MNET_ETHER_HDR_SIZE) != 0) {
			nexts[i] = NODE_NEXT_DROP;
		}
	}

	return mlib_worker_node_send_to_nexts(worker, this_node_rte_handle, frame->bufs, nexts,
					      frame->count);
}

static int init(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle)
{
	(void)this_node_rte_handle;

	struct mnet_interface_table *interface_table = worker->modules[MNET_WM_IFACE_TABLE];
	if (!interface_table) {
		MLIB_LOG_ERR("interface_table is required to be initialized for ethernet_input");
		return -EINVAL;
	}

	return 0;
}

MLIB_NODE_REGISTER(ip6_ethernet) = {.name = "ethernet-input",
				    .type = MLIB_NODE_TYPE_INTERNAL,
				    .process_frame = process_frame,
				    .init = init,
				    .nexts = {
					    [NODE_NEXT_DROP] = "drop",
					    [NODE_NEXT_IP6_INPUT] = "ip6-input",
				    }};
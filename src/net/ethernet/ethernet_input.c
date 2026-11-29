/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include <arpa/inet.h>
#include <stdint.h>

#include "mos/lib/core/buffer.h"
#include "mos/lib/core/log.h"
#include "mos/lib/core/pool.h"
#include "mos/lib/graph/frame.h"
#include "mos/lib/graph/worker.h"
#include "mos/net/ethernet/ethernet.h"

enum {
	NODE_NEXT_DROP,
	NODE_NEXT_INTERFACE_TX,
};

uint32_t process_frame(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle,
		       mlib_frame_handle_t frame_handle)
{
	(void)worker;
	(void)this_node_rte_handle;
	(void)frame_handle;

	struct mlib_frame *frame = mlib_get_frame(frame_handle);
	uint16_t nexts[MLIB_FRAME_MAX_SIZE];

	for (size_t i = 0; i < frame->count; i++) {
		struct mlib_buffer *buf = mlib_pool_get_buffer(worker->pool, frame->bufs[i]);
		if (buf->data_len < 14) {
			MLIB_LOG_DEBUG("err: buffer's data length is less than 14 bytes");
			continue;
		}

		struct ethernet_header *ether_hdr = mlib_buffer_get_data(buf);

		switch (ntohs(ether_hdr->ether_type)) {
		case MNET_ETHER_TYPE_IP4:
			MLIB_LOG_DEBUG("err: IPv4 is not supported");
			nexts[i] = NODE_NEXT_DROP;
			break;
		case MNET_ETHER_TYPE_ARP:
			MLIB_LOG_DEBUG("err: ARP is not supported");
			nexts[i] = NODE_NEXT_DROP;
			break;
		case MNET_ETHER_TYPE_IP6:
			nexts[i] = NODE_NEXT_INTERFACE_TX;
			break;
		default:
			MLIB_LOG_DEBUG("err: unknown or unsupported ether type. dropping....");
			nexts[i] = NODE_NEXT_DROP;
		}
	}

	return mlib_worker_node_send_to_nexts(worker, this_node_rte_handle, frame->bufs, nexts,
					      frame->count);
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

MLIB_NODE_REGISTER(ip6_ethernet) = {.name = "ethernet-input",
				    .type = MLIB_NODE_TYPE_INTERNAL,
				    .init = init,
				    .deinit = deinit,
				    .process_frame = process_frame,
				    .nexts = {
					    [NODE_NEXT_DROP] = "drop",
					    [NODE_NEXT_INTERFACE_TX] = "interface-tx",
				    }};
/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include <stdint.h>

#include "mos/mlib/core/buffer_pool.h"
#include "mos/mlib/graph/frame.h"
#include "mos/mlib/graph/node.h"
#include "mos/mlib/graph/worker.h"
#include "mos/mnet/scratch/ip6_scratch.h"
#include "mos/mnet/scratch/scratch.h"

enum {
	NODE_NEXT_DROP,
	NODE_NEXT_PUNT,
	NODE_NEXT_IP6_ICMP_INPUT,
	NODE_NEXT_ESP_DECRYPT,
};

static uint32_t process_frame(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle,
			      mlib_frame_handle_t frame_handle)
{
	struct mlib_frame *frame = mlib_frame_pool_get(worker->frame_pool, frame_handle);
	uint16_t nexts[MLIB_FRAME_MAX_SIZE];

	for (size_t i = 0; i < frame->count; i++) {
		struct mlib_buffer *buf = mlib_pool_get_buffer(worker->pool, frame->bufs[i]);
		struct mnet_scratch *scratch = (struct mnet_scratch *)buf->scratch;

		MOS_ASSERT(scratch->ip6_ext_hdrs.upper_proto != 0);

		if ((scratch->l3_flag & MNET_L3_TYPE_UNICAST)) {
			if (scratch->l3_flag & MNET_L3_TYPE_LINK_LOCAL) {
				nexts[i] = NODE_NEXT_DROP;
				continue;
			}
		}

		switch (scratch->ip6_ext_hdrs.upper_proto) {
		case MNET_IP_PROTO_TCP:
		case MNET_IP_PROTO_UDP:
		case MNET_IP_PROTO_IP6:
			break;
		case MNET_IP_PROTO_ESP:
			if (scratch->ip6_ext_hdrs.ext_frag != 0) {
				nexts[i] = NODE_NEXT_DROP;
			} else {
				nexts[i] = NODE_NEXT_ESP_DECRYPT;
			}
			continue;
		case MNET_IP_PROTO_ICMP6:
			nexts[i] = NODE_NEXT_IP6_ICMP_INPUT;
			continue;
		default:
			nexts[i] = NODE_NEXT_DROP;
			continue;
		}

		nexts[i] = NODE_NEXT_DROP;
	}

	return mlib_worker_node_send_to_nexts(worker, this_node_rte_handle, frame->bufs, nexts,
					      frame->count);
}

static int init(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle)
{
	(void)worker;
	(void)this_node_rte_handle;

	return 0;
}

static int deinit(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle)
{
	(void)worker;
	(void)this_node_rte_handle;

	return 0;
}

MLIB_NODE_REGISTER(ip6_local) = {
	.name = "ip6-local",
	.process_frame = process_frame,
	.deinit = deinit,
	.init = init,
	.type = MLIB_NODE_TYPE_INTERNAL,
	.nexts =
		{
			[NODE_NEXT_DROP] = "drop",
			[NODE_NEXT_PUNT] = "interface-tx@punt",
			[NODE_NEXT_IP6_ICMP_INPUT] = "ip6-icmp-input",
			[NODE_NEXT_ESP_DECRYPT] = "esp-decrypt",
		},
};

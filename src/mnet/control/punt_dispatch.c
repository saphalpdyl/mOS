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
#include "mos/mnet/ip6/icmp6.h"
#include "mos/mnet/scratch/scratch.h"

enum {
	NODE_NEXT_DROP,
	NODE_NEXT_IP6_REWRITE,
	NODE_NEXT_ICMP6_WRITE,
};

static uint32_t process_frame(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle,
			      mlib_frame_handle_t frame_handle)
{
	struct mlib_frame *frame = mlib_frame_pool_get(worker->frame_pool, frame_handle);
	uint16_t nexts[MLIB_FRAME_MAX_SIZE];

	for (size_t i = 0; i < frame->count; i++) {
		struct mlib_buffer *buf = mlib_pool_get_buffer(worker->pool, frame->bufs[i]);
		struct mnet_scratch *scratch = (struct mnet_scratch *)buf->scratch;

		scratch->general_flag = MNET_GENERAL_FLAG_PKT_GENERATED_LOCAL;

		MOS_ASSERT(buf->data_len != 0);

		switch (scratch->local_metadata.proto) {
		case MNET_IP_PROTO_ICMP6:
			nexts[i] = NODE_NEXT_ICMP6_WRITE;
			break;
		default:
			nexts[i] = NODE_NEXT_DROP;
		}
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

MLIB_NODE_REGISTER(punt_dispatch) = {
	.name = "punt-dispatch",
	.process_frame = process_frame,
	.deinit = deinit,
	.init = init,
	.type = MLIB_NODE_TYPE_INTERNAL,
	.nexts =
		{
			[NODE_NEXT_DROP] = "drop",
			[NODE_NEXT_ICMP6_WRITE] = "ip6-icmp-write",
			[NODE_NEXT_IP6_REWRITE] = "ip6-rewrite",
		},
};

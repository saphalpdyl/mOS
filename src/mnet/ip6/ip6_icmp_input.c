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
#include "mos/mnet/ip6/icmp6.h"
#include "mos/mnet/ip6/ip6_neigh.h"
#include "mos/mnet/scratch/scratch.h"

enum {
	NODE_NEXT_DROP,
	NODE_NEXT_PUNT,
	NODE_NEXT_ICMP_REWRITE,
};

static uint32_t process_frame(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle,
			      mlib_frame_handle_t frame_handle)
{
	struct mlib_frame *frame = mlib_frame_pool_get(worker->frame_pool, frame_handle);
	uint16_t nexts[MLIB_FRAME_MAX_SIZE];

	for (size_t i = 0; i < frame->count; i++) {
		struct mlib_buffer *buf = mlib_pool_get_buffer(worker->pool, frame->bufs[i]);
		struct mnet_scratch *scratch = (struct mnet_scratch *)buf->scratch;

		memcpy(&scratch->icmp,
		       mlib_buffer_get_data_with_offset(buf, scratch->ip6_ext_hdrs.ext_upper_proto),
		       sizeof(struct mnet_icmp6_header));

		switch (scratch->icmp.type) {
		case MNET_ICMP6_TYPE_ECHO_REQ:
			nexts[i] = NODE_NEXT_ICMP_REWRITE;
			break;
		case MNET_ICMP6_TYPE_TIME_EXCD:
		case MNET_ICMP6_TYPE_DST_UNREACHABLE:
		case MNET_ICMP6_TYPE_PKT_TOO_BIG:
		case MNET_ICMP6_TYPE_ECHO_REP:
			scratch->punt_reason = MNET_PUNT_REASON_ICMP_ECHO_REPLY;
			nexts[i] = NODE_NEXT_PUNT;
			break;
		case MNET_ICMP6_TYPE_PARAM_PROB:
			scratch->punt_reason = MNET_PUNT_REASON_REPORT_TO_CONTROL_PLANE;
			nexts[i] = NODE_NEXT_PUNT;
			break;

		/* Defined in ip6_neigh.h */
		case MNET_ICMP6_TYPE_NA:
		case MNET_ICMP6_TYPE_RA:
		case MNET_ICMP6_TYPE_NS:
		case MNET_ICMP6_TYPE_RS:
			scratch->punt_reason = MNET_PUNT_REASON_LEARN_NEIGH;
			nexts[i] = NODE_NEXT_PUNT;
			break;
		default:
			nexts[i] = NODE_NEXT_DROP;
			break;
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

MLIB_NODE_REGISTER(ip6_icmp_input) = {
	.name = "ip6-icmp-input",
	.process_frame = process_frame,
	.deinit = deinit,
	.init = init,
	.type = MLIB_NODE_TYPE_INTERNAL,
	.nexts =
		{
			[NODE_NEXT_DROP] = "drop",
			[NODE_NEXT_PUNT] = "interface-tx@punt",
			[NODE_NEXT_ICMP_REWRITE] = "ip6-icmp-rewrite",
		},
};

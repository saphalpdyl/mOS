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
#include "mos/mnet/ethernet/ethernet.h"
#include "mos/mnet/fib/adj.h"
#include "mos/mnet/fib/lko.h"
#include "mos/mnet/ip6/ip6.h"
#include "mos/mnet/ip6/ip6_hdr.h"
#include "mos/mnet/scratch/scratch.h"

enum {
	NODE_NEXT_DROP,
	NODE_NEXT_IP6_LOOKUP,
	NODE_NEXT_IP6_LOCAL,
};

static uint32_t process_frame(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle,
			      mlib_frame_handle_t frame_handle)
{
	(void)this_node_rte_handle;

	struct mlib_frame *frame = mlib_frame_pool_get(worker->frame_pool, frame_handle);
	uint16_t nexts[MLIB_FRAME_MAX_SIZE];

	MLIB_PROBE_BEGIN(MLIB_PROBE_IPINPUT);
	for (size_t i = 0; i < frame->count; i++) {
		struct mlib_buffer *buf = mlib_pool_get_buffer(worker->pool, frame->bufs[i]);
		struct mnet_ip6_header *ip6_hdr = mlib_buffer_get_data(buf);
		struct mnet_scratch *scratch = mlib_buffer_get_scratch(buf);

		if (__mos_unlikely(mnet_ip6_hdr_get_version(ip6_hdr) != 6)) {
			MLIB_LOG_ERR("ip6 header should have the version as 6");
			nexts[i] = NODE_NEXT_DROP;
			continue;
		}

		if (mnet_ip6_walk_hdr((const uint8_t *)ip6_hdr, ip6_hdr->payload_len,
				      &scratch->ip6_ext_hdrs) != 0) {
			nexts[i] = NODE_NEXT_DROP;
			continue;
		}

		if (mnet_ip6_is_link_local(ip6_hdr->da)) {
			scratch->l3_flag = MNET_L3_TYPE_LINK_LOCAL | MNET_L3_TYPE_UNICAST;
			nexts[i] = NODE_NEXT_IP6_LOCAL;
			continue;
		}

		if (mnet_ip6_is_multicast(ip6_hdr->da)) {
			scratch->l3_flag = MNET_L3_TYPE_MULTICAST;
		} else if (__mos_unlikely(mnet_ip6_is_unspecified(ip6_hdr->da))) {
			scratch->l3_flag = MNET_L3_TYPE_UNSPECIFIED;
		} else {
			scratch->l3_flag = MNET_L3_TYPE_UNICAST;
		}

		nexts[i] = NODE_NEXT_IP6_LOOKUP;
	}
	MLIB_PROBE_END(MLIB_PROBE_IPINPUT, frame->count);

	return mlib_worker_node_send_to_nexts(worker, this_node_rte_handle, frame->bufs, nexts,
					      frame->count);
}

MLIB_NODE_REGISTER(ip6_input) = {
	.name = "ip6-input",
	.type = MLIB_NODE_TYPE_INTERNAL,
	.process_frame = process_frame,
	.nexts =
		{
			[NODE_NEXT_DROP] = "drop",
			[NODE_NEXT_IP6_LOOKUP] = "ip6-lookup",
			[NODE_NEXT_IP6_LOCAL] = "ip6-local",
		},
};
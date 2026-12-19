/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include <stdlib.h>

#include "mos/common.h"
#include "mos/mlib/core/buffer_pool.h"
#include "mos/mlib/core/log.h"
#include "mos/mlib/graph/frame.h"
#include "mos/mlib/graph/node.h"
#include "mos/mlib/graph/worker.h"
#include "mos/mnet/fib/adj.h"
#include "mos/mnet/fib/lko.h"
#include "mos/mnet/ip6/icmp6.h"
#include "mos/mnet/ip6/ip6_hdr.h"
#include "mos/mnet/mnet.h"
#include "mos/mnet/scratch/scratch.h"
#include "mos/mnet/srv6/seg6.h"

enum {
	NODE_NEXT_DROP,
	NODE_NEXT_IP6_LOOKUP,
	NODE_NEXT_IP6_REWRITE,
	NODE_NEXT_ICMP6_REWRITE,
};

struct seg6_encap_data {
	struct mnet_fib_seg6_local_table *table;
	struct mnet_fib_adj_table *adj_table;
};

static __mos_always_inline int seg6_advance(struct mnet_ip6_hdr_ext_srh *srh_hdr,
					    struct mnet_ip6_header *hdr)
{
	if (srh_hdr->routing_hdr.segments_left == 0) {
		// TODO: rewalk until next SRH or drop
		return -ENOBUFS;
	}

	srh_hdr->routing_hdr.segments_left--;
	memcpy(hdr->da, srh_hdr->sids + srh_hdr->routing_hdr.segments_left, sizeof(mnet_ip6_t));

	return 0;
}

static uint32_t process_frame(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle,
			      mlib_frame_handle_t frame_handle)
{
	struct mlib_rte *rte = mlib_get_rte(this_node_rte_handle);
	struct mlib_frame *frame = mlib_frame_pool_get(worker->frame_pool, frame_handle);

	MOS_ASSERT(!!rte && !!frame);

	uint16_t nexts[MLIB_FRAME_MAX_SIZE];
	for (size_t i = 0; i < frame->count; i++) {
		struct mlib_buffer *buf = mlib_pool_get_buffer(worker->pool, frame->bufs[i]);

		MOS_ASSERT(((struct mnet_scratch *)buf->scratch)->seg6_idx != 0);

		if (__mos_unlikely(!buf)) {
			MLIB_LOG_ERR("buffer %d is missing its object in seg6_local.process_frame",
				     frame->bufs[i]);

			nexts[i] = NODE_NEXT_DROP;
			continue;
		}

		struct mnet_ip6_ext_hdr_scratch *ip6_ext_scratch =
			&((struct mnet_scratch *)buf->scratch)->ip6_ext_hdrs;
		if (__mos_unlikely(!ip6_ext_scratch->ext_srh)) {
			MLIB_LOG_ERR("ext_srh is invalid");
			nexts[i] = NODE_NEXT_DROP;
			continue;
		}

		struct mnet_ip6_hdr_ext_srh *srh_hdr =
			mlib_buffer_get_data_with_offset(buf, ip6_ext_scratch->ext_srh);

		if (__mos_unlikely(srh_hdr->routing_hdr.routing_type != 4)) {
			MLIB_LOG_ERR("srh recieved but routing header's type is %d instead "
				     "of 4.",
				     srh_hdr->routing_hdr.routing_type);
			nexts[i] = NODE_NEXT_DROP;
			continue;
		}

		// No need to check hop limit (already checked & reacted to in ip6-lookup)

		uint8_t max_LE = (srh_hdr->routing_hdr.hdr_ext_len / 2) - 1;
		if (__mos_unlikely(
			    (srh_hdr->last_entry > max_LE) ||
			    (srh_hdr->routing_hdr.segments_left > srh_hdr->last_entry + 1))) {
			// TODO: ICMP Parameter problem
			((struct mnet_scratch *)buf->scratch)->icmp.type =
				MNET_ICMP6_TYPE_PARAM_PROB;
			((struct mnet_scratch *)buf->scratch)->icmp.code = 0;
			((struct mnet_scratch *)buf->scratch)->icmp.ptr =
				ip6_ext_scratch->ext_srh +
				offsetof(struct mnet_ip6_hdr_ext_routing, segments_left);
			nexts[i] = NODE_NEXT_ICMP6_REWRITE;
			continue;
		}

		struct seg6_encap_data *data = rte->data;
		struct mnet_fib_seg6_local_entry s_entry;
		int res = mnet_fib_seg6_local_table_get(
			data->table, ((struct mnet_scratch *)buf->scratch)->seg6_idx, &s_entry);

		struct mnet_ip6_header *hdr = mlib_buffer_get_data(buf);
		if (__mos_unlikely(res != 0)) {
			MLIB_LOG_ERR("got a localsid without corresponding entry");
			nexts[i] = NODE_NEXT_DROP;
			continue;
		}

		switch (s_entry.behavior) {
		case MNET_SEG6_LOCAL_END:
			if (__mos_unlikely(seg6_advance(srh_hdr, hdr) != 0)) {
				MLIB_LOG_ERR("seg6 end could not advance");
				nexts[i] = NODE_NEXT_DROP;
				break;
			}
			nexts[i] = NODE_NEXT_IP6_LOOKUP;
			break;
		case MNET_SEG6_LOCAL_END_X:
			if (__mos_unlikely(seg6_advance(srh_hdr, hdr) != 0)) {
				MLIB_LOG_ERR("seg6 end_x could not advance");
				nexts[i] = NODE_NEXT_DROP;
				break;
			}
			((struct mnet_scratch *)buf->scratch)->adj_idx = s_entry.adj_idx;
			nexts[i] = NODE_NEXT_IP6_REWRITE;
			break;

		case MNET_SEG6_LOCAL_END_DT6:
		case MNET_SEG6_LOCAL_END_DT4:
		default:
			MLIB_LOG_ERR("unsupported seg6_local SID");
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

	struct seg6_encap_data *data = malloc(sizeof(struct seg6_encap_data));
	if (!data)
		return -ENOMEM;

	data->table = worker->modules[MNET_WM_SEG6_LOCAL_TABLE];
	data->adj_table = worker->modules[MNET_WM_ADJ_TABLE];

	MOS_ASSERT(data->table);
	MOS_ASSERT(data->adj_table);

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

MLIB_NODE_REGISTER(seg6_local) = {
	.name = "seg6-local",
	.init = init,
	.deinit = deinit,
	.process_frame = process_frame,
	.type = MLIB_NODE_TYPE_INTERNAL,
	.nexts =
		{
			[NODE_NEXT_DROP] = "drop",
			[NODE_NEXT_IP6_LOOKUP] = "ip6-lookup",
			[NODE_NEXT_IP6_REWRITE] = "ip6-rewrite",
			[NODE_NEXT_ICMP6_REWRITE] = "ip6-icmp-rewrite",
		},
};
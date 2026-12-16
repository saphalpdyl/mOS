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
#include "mos/mnet/ip6/ip6_hdr.h"
#include "mos/mnet/mnet.h"
#include "mos/mnet/scratch/scratch.h"
#include "mos/mnet/srv6/seg6.h"

enum {
	NODE_NEXT_DROP,
	NODE_NEXT_IP6_LOOKUP,
	NODE_NEXT_IP6_REWRITE,
	NODE_NEXT_IP6_ENCAP,
	NODE_NEXT_ICMP
};

struct seg6_encap_data {
	struct mnet_fib_seg6_local_table *table;
	struct mnet_fib_adj_table *adj_table;
};

static uint32_t process_frame(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle,
			      mlib_frame_handle_t frame_handle)
{
	struct mlib_rte *rte = mlib_get_rte(this_node_rte_handle);
	struct mlib_frame *frame = mlib_frame_pool_get(worker->frame_pool, frame_handle);
#ifndef NDEBUG
	if (!rte || !frame) {
		MLIB_LOG_ERR("either rte or frame is missing in seg6_local.process_frame");
		return -EINVAL;
	}
#endif

	uint16_t nexts[MLIB_FRAME_MAX_SIZE];
	for (size_t i = 0; i < frame->count; i++) {
		struct mlib_buffer *buf = mlib_pool_get_buffer(worker->pool, frame->bufs[i]);
		if (__mos_unlikely(!buf)) {
			MLIB_LOG_ERR("buffer %d is missing its object in seg6_local.process_frame",
				     frame->bufs[i]);

			nexts[i] = NODE_NEXT_DROP;
			continue;
		}

		struct mnet_ip6_ext_hdr_scratch *ip6_ext_scratch =
			&((struct mnet_scratch *)buf->scratch)->ip6_ext_hdrs;

		/* For reduced encapsulation cases, a packet can be sent IP6-in-IP encapped without
		 * a SRH header*/
		if (ip6_ext_scratch->ext_srh) {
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
			if (__mos_unlikely((srh_hdr->last_entry > max_LE) ||
					   (srh_hdr->routing_hdr.segments_left >
					    srh_hdr->last_entry + 1))) {
				// TODO: ICMP Parameter problem
				nexts[i] = NODE_NEXT_DROP;
				continue;
			}

			if (__mos_unlikely(srh_hdr->routing_hdr.segments_left != 0)) {
				MLIB_LOG_ERR("recieved a End.D* with SL != 0");
				nexts[i] = NODE_NEXT_DROP;
				continue;
			}
		}
#ifndef NDEBUG
		if (__mos_unlikely(!((struct mnet_scratch *)buf->scratch)->seg6_idx)) {
			MLIB_LOG_ERR("buffer sent to seg6_local without seg6_idx in the scratch");
			nexts[i] = NODE_NEXT_DROP;
			continue;
		}
#endif

		struct seg6_encap_data *data = rte->data;
		struct mnet_fib_seg6_local_entry s_entry;
		int res = mnet_fib_seg6_local_table_get(
			data->table, ((struct mnet_scratch *)buf->scratch)->seg6_idx, &s_entry);

		struct mnet_scratch *scr = (struct mnet_scratch *)buf->scratch;

		if (__mos_unlikely(res != 0)) {
			MLIB_LOG_ERR("got a localsid without corresponding entry");
			nexts[i] = NODE_NEXT_DROP;
			continue;
		}

		switch (s_entry.behavior) {
		case MNET_SEG6_LOCAL_END_DT6:
			scr->fib_idx = s_entry.vrf_idx;

			if (__mos_unlikely(scr->ip6_ext_hdrs.upper_proto != MNET_IP_PROTO_IP6)) {
				MLIB_LOG_ERR("DT6 decapped without a IP6 header");
				nexts[i] = NODE_NEXT_DROP;
				break;
			}

			mlib_buffer_strip_bytes(buf, scr->ip6_ext_hdrs.ext_upper_proto);

			nexts[i] = NODE_NEXT_IP6_LOOKUP;
			break;
		case MNET_SEG6_LOCAL_END_DT4:
		case MNET_SEG6_LOCAL_END:
			/* End.USD because it was easy to implement */
			if (__mos_unlikely(scr->ip6_ext_hdrs.upper_proto != 0)) {
				MLIB_LOG_ERR("DT6 decapped without a IP6 header");
				nexts[i] = NODE_NEXT_DROP;
				break;
			}
			mlib_buffer_strip_bytes(buf, scr->ip6_ext_hdrs.ext_upper_proto);
			nexts[i] = NODE_NEXT_IP6_LOOKUP;
			break;

		case MNET_SEG6_LOCAL_END_X:
		default:
			MLIB_LOG_ERR("unsupported seg6_local_decap SID");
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

	if (!data->table || !data->adj_table) {
		MLIB_LOG_ERR("either one of the GLT is not inited");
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

MLIB_NODE_REGISTER(seg6_local) = {
	.name = "seg6-local-decap",
	.init = init,
	.deinit = deinit,
	.process_frame = process_frame,
	.type = MLIB_NODE_TYPE_INTERNAL,
	.nexts =
		{
			[NODE_NEXT_DROP] = "drop",
			[NODE_NEXT_IP6_LOOKUP] = "ip6-lookup",
			[NODE_NEXT_IP6_REWRITE] = "ip6-rewrite",
		},
};

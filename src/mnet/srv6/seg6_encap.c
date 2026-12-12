/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 *
 * seg6_encap node: applies H.Encaps, H.Encaps.Red,
 *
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
	NODE_NEXT_ICMP,
};

struct seg6_encap_data {
	struct mnet_fib_seg6_encap_table *table;
	struct mnet_fib_adj_table *adj_table;
};

static uint32_t process_frame(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle,
			      mlib_frame_handle_t frame_handle)
{
	struct mlib_frame *frame = mlib_frame_pool_get(worker->frame_pool, frame_handle);
	struct mlib_rte *rte = mlib_get_rte(this_node_rte_handle);
	struct seg6_encap_data *data = rte->data;

	uint16_t nexts[MLIB_FRAME_MAX_SIZE];
	for (size_t i = 0; i < frame->count; i++) {
		struct mlib_buffer *buf = mlib_pool_get_buffer(worker->pool, frame->bufs[i]);
		struct mnet_scratch *scr = (struct mnet_scratch *)buf->scratch;
		struct mnet_fib_seg6_encap_entry *entry =
			mnet_fib_seg6_encap_table_get(data->table, scr->seg6_idx);

		if (__mos_unlikely(!entry)) {
			MLIB_LOG_ERR("got encap without corresponding entry");
			nexts[i] = NODE_NEXT_DROP;
			continue;
		}

		/* TODO: Copy flow labels and traffic class of inner packet for saving */

		/* SRv6 Encap may not fit in the headroom */
		struct mnet_ip6_header *hdr_ptr =
			mlib_buffer_prepend_bytes_with_move(buf, entry->rewrite_hdr_size);

		memcpy(hdr_ptr, entry->rewrite_hdr, entry->rewrite_hdr_size);
#ifndef NDEBUG
		if ((mos_ntohl(hdr_ptr->labels) >> 28) != 6) {
			MLIB_LOG_ERR("ip6 header's version is not 6. data might have been "
				     "corrupted during write");
			nexts[i] = NODE_NEXT_DROP;
			continue;
		}
#endif
		hdr_ptr->payload_len = mos_htons(buf->data_len - sizeof(struct mnet_ip6_header));
		nexts[i] = NODE_NEXT_IP6_LOOKUP;
	}

	return mlib_worker_node_send_to_nexts(worker, this_node_rte_handle, frame->bufs, nexts,
					      frame->count);
}

static int init(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle)
{
	struct seg6_encap_data *data = malloc(sizeof(struct seg6_encap_data));
	if (!data)
		return -ENOMEM;

	data->table = worker->modules[MNET_WM_SEG6_ENCAP_TABLE];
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
	.name = "seg6-encap",
	.init = init,
	.deinit = deinit,
	.process_frame = process_frame,
	.type = MLIB_NODE_TYPE_INTERNAL,
	.nexts =
		{
			[NODE_NEXT_DROP] = "drop",
			[NODE_NEXT_IP6_LOOKUP] = "ip6-lookup",
		},
};

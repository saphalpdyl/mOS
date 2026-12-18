/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/mlib/core/buffer_pool.h"
#include "mos/mlib/core/log.h"
#include "mos/mlib/graph/frame.h"
#include "mos/mlib/graph/node.h"
#include "mos/mlib/graph/worker.h"
#include "mos/mnet/interface.h"
#include "mos/mnet/interface_tx.h"
#include "mos/mnet/ip6/icmp6.h"
#include "mos/mnet/ip6/ip6_hdr.h"
#include "mos/mnet/mnet.h"
#include "mos/mnet/scratch/scratch.h"

enum {
	NODE_NEXT_DROP,
	NODE_NEXT_PUNT,
	NODE_NEXT_IP6_LOOKUP,
};

struct ip6_icmp_rewrite_node_data {
	struct mnet_interface_table *interface_table;
	struct tx_edge_map edge_map;
};

static __mos_always_inline struct ip6_icmp_rewrite_node_data *get_node_data(void *data)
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

		struct mnet_interface *iface =
			&get_node_data(rte->data)->interface_table->ifaces[buf->rx_if];

		if (__mos_unlikely((MOS_RCU_LOAD(iface->flags) & MNET_INTERFACE_FLAG_USED) == 0)) {
			/* If it's not USED */
			nexts[i] = NODE_NEXT_DROP;
			continue;
		}

		switch (scratch->icmp.type) {
		case MNET_ICMP6_TYPE_TIME_EXCD:
			/* Make edits here */
			mlib_buffer_prepend_bytes(buf, 8);

			struct icmp6_rewrite_header *rewrite_hdr = mlib_buffer_get_data(buf);
			rewrite_hdr->type = MNET_ICMP6_TYPE_TIME_EXCD;
			rewrite_hdr->code = 0;
			rewrite_hdr->chksm = 0;
			rewrite_hdr->_unused = 0;
			break;
		case MNET_ICMP6_TYPE_PKT_TOO_BIG:
		case MNET_ICMP6_TYPE_DST_UNREACHABLE:
		case MNET_ICMP6_TYPE_ECHO_REP:
		case MNET_ICMP6_TYPE_PARAM_PROB:
		case MNET_ICMP6_TYPE_ECHO_REQ:
		default:
			nexts[i] = NODE_NEXT_DROP;
			continue;
		}

		/* Adding the pseudo header */
		mlib_buffer_prepend_bytes(buf, sizeof(struct mnet_ip6_header));
		struct mnet_ip6_header *ip_hdr = mlib_buffer_get_data(buf);
		ip_hdr->hop_limit = 64;
		ip_hdr->labels = mos_htonl(6 << 28);
		ip_hdr->next_hdr = MNET_IP_PROTO_ICMP6;
		uint32_t icmp_len = (uint16_t)(buf->data_len - sizeof(struct mnet_ip6_header));
		ip_hdr->payload_len = mos_htons(icmp_len);

		struct mnet_ip6_header *old_hdr =
			mlib_buffer_get_data_with_offset(buf, sizeof(struct mnet_ip6_header) + 8);

		memcpy(ip_hdr->da, old_hdr->sa, sizeof(mnet_ip6_t));
		memcpy(ip_hdr->sa, iface->ip6_addrs[0], sizeof(mnet_ip6_t));

		/* Checksum: pseudo-header (sa, da, length, next header) + the ICMPv6 message */
		struct icmp6_rewrite_header *icmp =
			mlib_buffer_get_data_with_offset(buf, sizeof(struct mnet_ip6_header));
		icmp->chksm = 0;

		uint32_t sum = 0;
		sum = mnet_csum_add(sum, ip_hdr->sa, 2 * sizeof(mnet_ip6_t));
		sum += icmp_len;
		sum += MNET_IP_PROTO_ICMP6;
		sum = mnet_csum_add(sum, (const uint8_t *)icmp, icmp_len);

		uint16_t csum = mnet_csum_finish(sum);
		uint8_t *csum_bytes = (uint8_t *)&icmp->chksm;
		csum_bytes[0] = csum >> 8;
		csum_bytes[1] = csum & 0xFF;

		nexts[i] = NODE_NEXT_IP6_LOOKUP;
	}

	return mlib_worker_node_send_to_nexts(worker, this_node_rte_handle, frame->bufs, nexts,
					      frame->count);
}

static int init(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle)
{
	struct ip6_icmp_rewrite_node_data *data = malloc(sizeof(*data));
	if (!data)
		return -ENOMEM;

	data->interface_table = worker->modules[MNET_WM_IFACE_TABLE];

	if (!data->interface_table) {
		MLIB_LOG_ERR("interface_table is null during init");
		free(data);
		return -EINVAL;
	}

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

MLIB_NODE_REGISTER(ip6_icmp_rewrite) = {
	.name = "ip6-icmp-rewrite",
	.process_frame = process_frame,
	.deinit = deinit,
	.init = init,
	.type = MLIB_NODE_TYPE_INTERNAL,
	.nexts =
		{
			[NODE_NEXT_DROP] = "drop",
			[NODE_NEXT_PUNT] = "interface-tx@punt",
			[NODE_NEXT_IP6_LOOKUP] = "ip6-lookup",
		},
};
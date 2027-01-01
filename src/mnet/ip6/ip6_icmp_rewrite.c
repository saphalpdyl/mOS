/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/common.h"
#include "mos/mlib/core/buffer.h"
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

struct ip6_icmp_write_node_data {
	struct mnet_interface_table *interface_table;
	struct tx_edge_map edge_map;
};

static __mos_always_inline struct ip6_icmp_write_node_data *get_node_data(void *data)
{
	return data;
}

static __mos_always_inline void
prepend_pseduo_ip6_hdr(struct mlib_buffer *buf, struct mnet_interface *iface, uint32_t *icmp_len)
{

	/* Adding the pseudo header */
	mlib_buffer_prepend_bytes(buf, sizeof(struct mnet_ip6_header));
	struct mnet_ip6_header *ip_hdr = mlib_buffer_get_data(buf);
	ip_hdr->hop_limit = 64;
	ip_hdr->labels = mos_htonl(6 << 28);
	ip_hdr->next_hdr = MNET_IP_PROTO_ICMP6;

	if (buf->data_len > 1280)
		buf->data_len = 1280;

	*icmp_len = (uint16_t)(buf->data_len - sizeof(struct mnet_ip6_header));
	ip_hdr->payload_len = mos_htons(*icmp_len);

	struct mnet_ip6_header *old_hdr =
		mlib_buffer_get_data_with_offset(buf, sizeof(struct mnet_ip6_header) + 8);

	memcpy(ip_hdr->da, old_hdr->sa, sizeof(mnet_ip6_t));

	mnet_ip6_t *addr = mnet_interface_global_addr_get(iface, 0);
	if (__mos_unlikely(!addr)) {
		addr = mnet_interface_link_local_addr_get(iface, 0);
	}

	memcpy(ip_hdr->sa, addr, sizeof(mnet_ip6_t));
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

		if (scratch->ip6_ext_hdrs.upper_proto == MNET_IP_PROTO_ICMP6) {
			struct mnet_icmp6_header *icmp_hdr = mlib_buffer_get_data_with_offset(
				buf, scratch->ip6_ext_hdrs.ext_upper_proto);
			if (icmp_hdr->type < 127) {
				nexts[i] = NODE_NEXT_DROP;
				continue;
			}
		}

		struct mnet_icmp6_rewrite_header *rewrite_hdr;
		uint32_t icmp_len = 0;

		switch (scratch->icmp.type) {
		case MNET_ICMP6_TYPE_TIME_EXCD:
			/* Make edits here */
			mlib_buffer_prepend_bytes(buf, 8);

			rewrite_hdr = mlib_buffer_get_data(buf);
			rewrite_hdr->type = MNET_ICMP6_TYPE_TIME_EXCD;
			rewrite_hdr->code = 0;
			rewrite_hdr->_unused = 0;

			prepend_pseduo_ip6_hdr(buf, iface, &icmp_len);
			break;

		case MNET_ICMP6_TYPE_DST_UNREACHABLE:
			if ((scratch->l3_flag & MNET_L3_TYPE_CAST_MASK) == MNET_L3_TYPE_MULTICAST) {
				/* Cannot reply to a Multicast address */
				nexts[i] = NODE_NEXT_DROP;
				continue;
			}

			mlib_buffer_prepend_bytes(buf, 8);

			rewrite_hdr = mlib_buffer_get_data(buf);
			rewrite_hdr->type = MNET_ICMP6_TYPE_DST_UNREACHABLE;
			rewrite_hdr->code = 0;
			rewrite_hdr->_unused = 0;

			prepend_pseduo_ip6_hdr(buf, iface, &icmp_len);
			break;
		case MNET_ICMP6_TYPE_ECHO_REQ:
			/* Cursor at ip6 packet */
			{
				struct mnet_icmp6_echo_request_header *req_hdr =
					mlib_buffer_get_data_with_offset(
						buf, scratch->ip6_ext_hdrs.ext_upper_proto);

				req_hdr->common_hdr.type = MNET_ICMP6_TYPE_ECHO_REP;
				req_hdr->common_hdr.code = 0;

				rewrite_hdr = (struct mnet_icmp6_rewrite_header *)req_hdr;
				icmp_len = buf->data_len - scratch->ip6_ext_hdrs.ext_upper_proto;

				struct mnet_ip6_header *ip6_header = mlib_buffer_get_data(buf);
				memcpy(ip6_header->da, ip6_header->sa, sizeof(mnet_ip6_t));

				memcpy(ip6_header->sa, mnet_interface_global_addr_get(iface, 0),
				       sizeof(mnet_ip6_t));
			}
			break;
		case MNET_ICMP6_TYPE_PARAM_PROB:
			MOS_ASSERT(scratch->icmp.ptr != 0);

			mlib_buffer_prepend_bytes(buf, 8);

			rewrite_hdr = mlib_buffer_get_data(buf);
			rewrite_hdr->type = MNET_ICMP6_TYPE_PARAM_PROB;
			rewrite_hdr->code = 0;
			((struct mnet_icmp6_parameter_problem_header *)rewrite_hdr)->ptr =
				mos_htonl(scratch->icmp.ptr);

			prepend_pseduo_ip6_hdr(buf, iface, &icmp_len);

			break;
		case MNET_ICMP6_TYPE_PKT_TOO_BIG:
			MOS_ASSERT(scratch->icmp.mtu != 0);

			mlib_buffer_prepend_bytes(buf, 8);

			rewrite_hdr = mlib_buffer_get_data(buf);
			rewrite_hdr->type = MNET_ICMP6_TYPE_PKT_TOO_BIG;
			rewrite_hdr->code = 0;
			((struct mnet_icmp6_pkt_too_big_header *)rewrite_hdr)->mtu =
				mos_htonl(scratch->icmp.mtu);

			prepend_pseduo_ip6_hdr(buf, iface, &icmp_len);
			break;

		case MNET_ICMP6_TYPE_ECHO_REP:
		default:
			nexts[i] = NODE_NEXT_DROP;
			continue;
		}

		scratch->icmp.code = rewrite_hdr->code;
		scratch->icmp.type = rewrite_hdr->type;
		scratch->ip6_ext_hdrs.upper_proto = MNET_IP_PROTO_ICMP6;
		scratch->ip6_ext_hdrs.ext_upper_proto = sizeof(struct mnet_ip6_header);

		/* Checksum last, once the addresses and every ICMP byte are final */
		struct mnet_ip6_header *ip_hdr = mlib_buffer_get_data(buf);
		rewrite_hdr->chksm = 0;
		rewrite_hdr->chksm = mos_htons(
			mnet_ip6_upper_csum(ip_hdr, rewrite_hdr, icmp_len, MNET_IP_PROTO_ICMP6));

		nexts[i] = NODE_NEXT_IP6_LOOKUP;
	}

	return mlib_worker_node_send_to_nexts(worker, this_node_rte_handle, frame->bufs, nexts,
					      frame->count);
}

static int init(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle)
{
	struct ip6_icmp_write_node_data *data = malloc(sizeof(*data));
	if (!data)
		return -ENOMEM;

	data->interface_table = worker->modules[MNET_WM_IFACE_TABLE];
	MOS_ASSERT(data->interface_table != NULL);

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

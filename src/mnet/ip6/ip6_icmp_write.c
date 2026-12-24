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
#include "mos/mnet/ip6/ip6_neigh.h"
#include "mos/mnet/mnet.h"
#include "mos/mnet/scratch/scratch.h"

enum {
	NODE_NEXT_DROP,
	NODE_NEXT_IP6_LOOKUP,
	NODE_NEXT_IP6_REWRITE,
	NODE_NEXT_IP6_MCAST_WRITE,
};

struct ip6_icmp_write_node_data {
	struct mnet_interface_table *interface_table;
};

static __mos_always_inline struct ip6_icmp_write_node_data *get_node_data(void *data)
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
			&get_node_data(rte->data)->interface_table->ifaces[1];

		struct mnet_icmp6_rewrite_header *rewrite_hdr;
		struct mnet_ip6_header *ip6_hdr;
		uint32_t icmp_len = 0;

		switch (scratch->icmp.type) {
		case MNET_ICMP6_TYPE_ECHO_REQ:
			/* We assume the pkt comes with da but without sa*/
			/* ICMP6 always will come with a cursor in ip6_header */
			ip6_hdr = mlib_buffer_get_data(buf);

			MOS_ASSERT(buf->data_len == (sizeof(struct mnet_ip6_header) +
						     sizeof(struct mnet_icmp6_rewrite_header) +
						     sizeof(struct mnet_icmp6_mos_body)));

			rewrite_hdr = mlib_buffer_get_data_with_offset(
				buf, sizeof(struct mnet_ip6_header));

			ip6_hdr->hop_limit = 64;
			ip6_hdr->labels = mos_htonl(6 << 28);
			ip6_hdr->next_hdr = MNET_IP_PROTO_ICMP6;

			icmp_len = (uint16_t)(buf->data_len - sizeof(struct mnet_ip6_header));
			ip6_hdr->payload_len = mos_htons(icmp_len);

			mnet_ip6_t *addr = mnet_interface_global_addr_get(iface, 0);
			if (__mos_unlikely(!addr)) {
				addr = mnet_interface_link_local_addr_get(iface, 0);
			}

			memcpy(ip6_hdr->sa, addr, sizeof(mnet_ip6_t));
			nexts[i] = NODE_NEXT_IP6_LOOKUP;

			break;
		case MNET_ICMP6_TYPE_RA:
		case MNET_ICMP6_TYPE_NA:
		case MNET_ICMP6_TYPE_NS:
			/* We assume the cursor is in the ip6_header*/
			ip6_hdr = mlib_buffer_get_data(buf);
			ip6_hdr->hop_limit = 255;
			ip6_hdr->labels = mos_htonl(6 << 28);
			ip6_hdr->next_hdr = MNET_IP_PROTO_ICMP6;

			icmp_len = (uint16_t)(buf->data_len - sizeof(struct mnet_ip6_header));
			ip6_hdr->payload_len = mos_htons(icmp_len);

			/* IPv6 SA/DA already assigned by the c-core */

			rewrite_hdr = mlib_buffer_get_data_with_offset(
				buf, sizeof(struct mnet_ip6_header));

			nexts[i] = scratch->l3_flag & MNET_L3_TYPE_UNICAST
					   ? NODE_NEXT_IP6_REWRITE
					   : NODE_NEXT_IP6_MCAST_WRITE;
			break;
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

	struct mlib_rte *rte = mlib_get_rte(this_node_rte_handle);

	MOS_ASSERT(rte != NULL);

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

MLIB_NODE_REGISTER(ip6_icmp_write) = {
	.name = "ip6-icmp-write",
	.process_frame = process_frame,
	.deinit = deinit,
	.init = init,
	.type = MLIB_NODE_TYPE_INTERNAL,
	.nexts =
		{
			[NODE_NEXT_DROP] = "drop",
			[NODE_NEXT_IP6_LOOKUP] = "ip6-lookup",
			[NODE_NEXT_IP6_REWRITE] = "ip6-rewrite",
			[NODE_NEXT_IP6_MCAST_WRITE] = "ip6-mcast-write",
		},
};

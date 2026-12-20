/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/mctrl/ccore.h"
#include "mos/mlib/core/buffer_pool.h"
#include "mos/mlib/core/log.h"
#include "mos/mnet/control/ping.h"
#include "mos/mnet/control/punt.h"
#include "mos/mnet/endian.h"
#include "mos/mnet/interface.h"
#include "mos/mnet/ip6/icmp6.h"
#include "mos/mnet/mnet.h"
#include "mos/mnet/scratch/scratch.h"

void mctrl_punt_ring_poll(struct mctrl_instance *instance)
{
	struct mnet_interface_table *iface_table =
		instance->glts_store.modules[MNET_WM_IFACE_TABLE];
	struct mnet_interface *punt_iface =
		mnet_interface_table_get(iface_table, MNET_INTERFACE_RES_PUNT);
	struct mnet_punt_data *data = punt_iface->port;

#define MCTRL_PUNT_POLL_CCORE_MAX 32

	for (uint8_t i = 0; i < instance->n_workers; i++) {
		/* rx the dcore's tx-rings */
		struct mlib_ring *ring = &data->tx_rings[i];
		struct mlib_ring_desc descs[MCTRL_PUNT_POLL_CCORE_MAX];
		uint32_t n_got = mlib_ring_fetch(ring, (struct mlib_ring_desc *)descs,
						 MCTRL_PUNT_POLL_CCORE_MAX);

		for (uint32_t pkt_i = 0; pkt_i < n_got; pkt_i++) {
			struct mlib_buffer *buf = mlib_pool_get_buffer(
				instance->workers[mctrl_dcore_ids[i]]->pool, descs[pkt_i].buf_idx);
			struct mnet_scratch *scratch = (void *)buf->scratch;

			switch (scratch->punt_reason) {
			case MNET_PUNT_REASON_ICMP_ECHO_REPLY: {
				struct mnet_ping_request_table *ping_request_table =
					instance->glts_store.modules[MNET_WM_PING_REQUEST_TABLE];
				MOS_ASSERT(ping_request_table != NULL);

				MLIB_LOG_INFO("ext_upper_proto value is %d",
					      scratch->ip6_ext_hdrs.ext_upper_proto);
				struct mnet_icmp6_echo_request_header *icmp_hdr =
					mlib_buffer_get_data_with_offset(
						buf, scratch->ip6_ext_hdrs.ext_upper_proto);

				MLIB_LOG_INFO("we got %d ping_request_table entires",
					      ping_request_table->n_elts);

				uint16_t identifier = mos_ntohs(icmp_hdr->identifier);

				if (identifier == mnet_ping_request_table_IDX_INVALID ||
				    identifier >= MNET_PING_REQUEST_MAX_N) {
					continue;
				}

				struct mnet_ping_request_entry *entry =
					mnet_ping_request_table_get(ping_request_table, identifier);
				if (!entry || entry->identifier != identifier) {
					continue;
				}

				struct mnet_icmp6_mos_body *icmp_body =
					mlib_buffer_get_data_with_offset(
						buf,
						scratch->ip6_ext_hdrs.ext_upper_proto +
							sizeof(struct
							       mnet_icmp6_echo_request_header));

				entry->rtt_ns = buf->rx_timestamp - icmp_body->tx_timestamp;
				entry->done = 1;
				mnet_ping_request_table_replace(ping_request_table, identifier,
								*entry);
				continue;
			}
			case MNET_PUNT_REASON_REPORT_TO_CONTROL_PLANE:
			case MNET_PUNT_REASON_ND_ENTRY:
			case MNET_PUNT_REASON_NS_ENTRY:
			default:
				continue;
			}
		}

		mlib_ring_ack_fetch(ring, n_got);
	}
}

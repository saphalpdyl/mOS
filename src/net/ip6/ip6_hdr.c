/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/net/ip6/ip6_hdr.h"

#include <errno.h>

#include "mos/net/ip6/ip6.h"

int mnet_ip6_walk_hdr(const uint8_t *const buffer, uint32_t buffer_max_offset,
		      struct mnet_ip6_ext_hdr_scratch *scratch)
{
	scratch->ext_upper_proto = 0;
	scratch->ext_frag = 0;
	scratch->ext_srh = 0;

	uint16_t off = 0;
	for (int i = 0; i < MNET_IP6_MAX_WALK_DEPTH + 1; i++) {
		uint8_t next_hdr = 0;
		uint16_t ext_len = 0;
		if (i == 0) {
			/* We start at the IPv6 header */
			next_hdr = ((struct mnet_ip6_header *)buffer)->next_hdr;
			ext_len = MNET_IP6_HDR_SIZE;
		} else {
			struct mnet_ip6_ovr_ext_hdr_common *hdr_com =
				(struct mnet_ip6_ovr_ext_hdr_common *)(buffer + off);
			next_hdr = hdr_com->next_hdr;
			ext_len = (hdr_com->hdr_ext_len + 1) * 8;
		}

		off += ext_len;
		if (__mos_unlikely(off >= buffer_max_offset)) {
			return -EINVAL;
		}

		/* buffer is pointing at the next_hdr */
		switch (next_hdr) {
		case MNET_IP6_EXT_PROTO_NO_NEXT:
			return 0;
		case MNET_IP_PROTO_TCP:
		case MNET_IP_PROTO_UDP:
		case MNET_IP_PROTO_ICMP6:
		case MNET_IP6_EXT_PROTO_ETHER:
		case MNET_IP_PROTO_ESP:
		case MNET_IP_PROTO_IP6:
			scratch->upper_proto = next_hdr;
			scratch->ext_upper_proto = off;
			return 0;
		case MNET_IP6_EXT_PROTO_ROUTING:
			scratch->ext_srh = off;
			break;
		case MNET_IP6_EXT_PROTO_FRAG:
			scratch->ext_frag = off;
			break;
		default:
			break;
		}
	}

	return 0;
}

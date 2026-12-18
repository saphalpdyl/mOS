/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_IP6_HDR_H
#define MOS_IP6_HDR_H

#include <stdint.h>

#include "mos/mnet/endian.h"
#include "mos/mnet/ip6/ip6.h"

#include "../scratch/scratch.h"

#define MNET_IP6_HDR_SIZE	40
#define MNET_IP6_MAX_WALK_DEPTH 5

/*
 *	RFC 8200 sec. 3
	+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
	|Version| Traffic Class |           Flow Label                  |
	+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
	|         Payload Length        |  Next Header  |   Hop Limit   |
	+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
	|                                                               |
	+                                                               +
	|                                                               |
	+                         Source Address                        +
	|                                                               |
	+                                                               +
	|                                                               |
	+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
	|                                                               |
	+                                                               +
	|                                                               |
	+                      Destination Address                      +
	|                                                               |
	+                                                               +
	|                                                               |
	+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
*/

struct __attribute__((packed)) mnet_ip6_header {
	uint32_t labels; // version, traffic class, flow label
	uint16_t payload_len;
	uint8_t next_hdr;
	uint8_t hop_limit;

	mnet_ip6_t sa;
	mnet_ip6_t da;
};

_Static_assert(sizeof(struct mnet_ip6_header) == MNET_IP6_HDR_SIZE,
	       "ip6 header must be exactly 40 bytes long");

/*
 * Upper-layer checksum (RFC 8200 8.1): pseudo-header (sa, da, len, proto) + len bytes at upper.
 * Call last, with every field final and the checksum field zeroed
 */
static __mos_always_inline uint16_t mnet_ip6_upper_csum(const struct mnet_ip6_header *ip_hdr,
							const void *upper, uint32_t len,
							uint8_t proto)
{
	uint32_t sum = mnet_csum_add(0, ip_hdr->sa, 2 * sizeof(mnet_ip6_t));
	sum += len;
	sum += proto;
	sum = mnet_csum_add(sum, upper, len);

	return mnet_csum_finish(sum);
}

/* _ovr_ means overlay i.e we will only use this to access data without ever storing it */
struct __attribute__((packed)) mnet_ip6_ovr_ext_hdr_common {
	uint8_t next_hdr;
	uint8_t hdr_ext_len;
};

_Static_assert(sizeof(struct mnet_ip6_ovr_ext_hdr_common) == 2, "");

/*
 * Walks through the header until MAX_HEADER_DEPTH
 */
static __mos_always_inline int mnet_ip6_walk_hdr(const uint8_t *const buffer,
						 uint32_t buffer_max_offset,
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
			scratch->upper_proto = next_hdr;
			scratch->ext_upper_proto = off;
			break;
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
			return 0;
		default:
			/* Unknown header, stop */
			return 0;
		}
	}

	return 0;
}

static __mos_always_inline uint8_t mnet_ip6_hdr_get_version(const struct mnet_ip6_header *hdr)
{
	return mos_ntohl(hdr->labels) >> 28;
}

static __mos_always_inline uint8_t mnet_ip6_hdr_get_traffic_class(const struct mnet_ip6_header *hdr)
{
	return (mos_ntohl(hdr->labels) >> 20) & 0xFF;
}

static __mos_always_inline uint32_t mnet_ip6_hdr_get_flow_label(const struct mnet_ip6_header *hdr)
{
	return mos_ntohl(hdr->labels) & 0xFFFFF;
}

struct mnet_ip6_hdr_ext_routing {
	uint8_t next_hdr;
	uint8_t hdr_ext_len;
	uint8_t routing_type;
	uint8_t segments_left;
};

/* Extension headers */
/*
	  0                   1                   2                   3
	0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1
	+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
	| Next Header   |  Hdr Ext Len  | Routing Type  | Segments Left |
	+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
	|  Last Entry   |     Flags     |              Tag              |
	+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
	|                                                               |
	|            Segment List[0] (128-bit IPv6 address)             |
	|                                                               |
	|                                                               |
	+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
	|                                                               |
	|                                                               |
				...
	|                                                               |
	|                                                               |
	+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
	|                                                               |
	|            Segment List[n] (128-bit IPv6 address)             |
	|                                                               |
	|                                                               |
	+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
	//                                                             //
	//         Optional Type Length Value objects (variable)       //
	//                                                             //
	+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
*/
struct __attribute__((packed)) mnet_ip6_hdr_ext_srh {
	struct mnet_ip6_hdr_ext_routing routing_hdr;
	uint8_t last_entry;
	uint8_t flags;
	uint16_t tag;
	mnet_ip6_t sids[]; /* variable length */
};

#endif // MOS_IP6_HDR_H

/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_IP6_HDR_H
#define MOS_IP6_HDR_H

#include <stdint.h>

#include "mos/net/endian.h"
#include "mos/net/ip6/ip6.h"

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

/* _ovr_ means overlay i.e we will only use this to access data without ever storing it */
struct __attribute__((packed)) mnet_ip6_ovr_ext_hdr_common {
	uint8_t next_hdr;
	uint8_t hdr_ext_len;
};

_Static_assert(sizeof(struct mnet_ip6_ovr_ext_hdr_common) == 2, "");

/*
 * Walks through the header until MAX_HEADER_DEPTH
 */
int mnet_ip6_walk_hdr(const uint8_t *buffer, uint32_t buffer_max_offset,
		      struct mnet_ip6_ext_hdr_scratch *scratch);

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

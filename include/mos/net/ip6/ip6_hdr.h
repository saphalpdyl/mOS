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

#define MNET_IP6_HDR_SIZE 40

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
 *
 */
int mnet_ip6_walk_hdr(const struct mnet_ip6_header *starting_hdr);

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

#endif // MOS_IP6_HDR_H

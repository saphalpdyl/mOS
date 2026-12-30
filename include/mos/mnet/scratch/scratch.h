/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_SCRATCH_H
#define MOS_SCRATCH_H

#include "mos/mlib/core/buffer.h"
#include "mos/mnet/scratch/ip6_scratch.h"

#define MNET_L2_TYPE_BROADCAST 0x1
#define MNET_L2_TYPE_UNICAST   0x2
#define MNET_L2_TYPE_MULTICAST 0x4

#define MNET_L3_TYPE_UNICAST	 0x1
#define MNET_L3_TYPE_MULTICAST	 0x2
#define MNET_L3_TYPE_BROADCAST	 0x4
#define MNET_L3_TYPE_UNSPECIFIED 0x0
#define MNET_L3_TYPE_LINK_LOCAL	 0x10

#define MNET_L3_TYPE_CAST_MASK	0x0F
#define MNET_L3_TYPE_SCOPE_MASK 0xF0

#define MNET_IP_PROTO_TCP   6
#define MNET_IP_PROTO_UDP   17
#define MNET_IP_PROTO_IP6   41
#define MNET_IP_PROTO_ESP   50
#define MNET_IP_PROTO_ICMP6 58

#define MNET_GENERAL_FLAG_PKT_GENERATED_LOCAL 0x1
#define MNET_GENERAL_FLAG_PKT_DROP	      0x2

_Static_assert(((MNET_L3_TYPE_LINK_LOCAL | MNET_L3_TYPE_UNICAST) & MNET_L3_TYPE_SCOPE_MASK) ==
		       MNET_L3_TYPE_LINK_LOCAL,
	       "scope mask should mask the upper nibble");
_Static_assert(((MNET_L3_TYPE_LINK_LOCAL | MNET_L3_TYPE_UNICAST) & MNET_L3_TYPE_CAST_MASK) ==
		       MNET_L3_TYPE_UNICAST,
	       "cast mask should mask the lower nibble");

struct __attribute__((packed)) mnet_scratch {
	/* MNET_L2_TYPE_* */
	/* writer: ethernet-input */
	/* reader: none yet */
	uint8_t l2_flag;

	/* MNET_L3_TYPE_* */
	/* writer: ip6-input */
	/* reader: ip6-local, ip6-icmp-rewrite */
	uint8_t l3_flag;

	/* MNET_GENERAL_FLAG_* */
	/* writer: punt-dispatch punt_poll:NS */
	/* reader: ip6-rewrite */
	uint8_t general_flag;

	/* writer: seg6-decap (End.DT6 table); 0 from the template */
	/* reader: ip6-lookup */
	uint32_t fib_idx;

	/* writer: ip6-icmp-input */
	/* reader: ccore */
	uint8_t punt_reason;

	union {
		/* writer: ip6-lookup (the lko's target) */
		uint32_t obj_idx;

		/* Same bytes as obj_idx, read under the lko's type */
		/* writer: seg6-local (End.X) */
		/* reader: ip6-rewrite */
		uint32_t adj_idx;

		/* reader: seg6-local, seg6-decap, seg6-encap */
		uint32_t seg6_idx;

		/* writer: ip6-lookup */
		/* reader: ip6-tun-rewrite*/
		uint32_t tx_if; /* TUN LKO stores ifindex pointing to a tun interface */

		/* writer: ip6-tun-rewrite */
		/* reader: esp-encrypt */
		uint32_t sa_idx;
	};
	/* writer: ip6-input; ip6-icmp-rewrite / -write after rebuilding a packet */
	/* reader: ip6-local, ip6-icmp-*, seg6-local, seg6-decap, esp-encrypt */
	struct mnet_ip6_ext_hdr_scratch ip6_ext_hdrs;

	/* Injected packets only, where ip6-input never ran */
	/* writer: mnet_create_icmp6_echo_packet,punt_poll (ccore) */
	/* reader: punt-dispatch ip6-mcast-write*/
	struct {
		uint16_t proto;
		uint32_t tx_if;
	} local_metadata;

	/* writer: ip6-lookup, seg6-local (errors to send), ip6-icmp-input (received header),
	 * ip6-icmp-rewrite / -write (the message they built), mnet_create_icmp6_echo_packet,
	 * punt_poll (ccore)
	 */
	/* reader: ip6-icmp-input, ip6-icmp-rewrite, ip6-icmp-write, punt_poll (ccore) */
	struct {
		uint8_t type;
		uint8_t code;
		union {
			uint16_t chcksum;
			/* Parameter Problem pointer */
			/* writer: seg6-local */
			/* reader: ip6-icmp-rewrite */
			uint32_t ptr;

			/* writer: ip6-tun-rewrite */
			/* reader: ip6-icmp-rewrite */
			uint32_t mtu;
		};
	} icmp;
};

_Static_assert(sizeof(struct mnet_scratch) < MLIB_BUF_SCRATCH_SIZE,
	       "must fit within scratch space");

#endif // MOS_SCRATCH_H

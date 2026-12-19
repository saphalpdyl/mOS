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
	uint8_t l2_flag; /* MNET_L2_TYPE_* */
	uint8_t l3_flag; /* MNET_L3_TYPE_* */
	uint8_t general_flag;
	uint32_t fib_idx;

	union {
		uint32_t obj_idx; /* Used by writers */

		/* Used by readers*/
		uint32_t adj_idx;
		uint32_t seg6_idx;
		struct {
			uint8_t type;
			uint8_t code;
			union {
				uint16_t chcksum;
				uint16_t ptr; /* Used in ICMP Parameter Problem */
			};
		} icmp;
	};
	union {
		struct mnet_ip6_ext_hdr_scratch ip6_ext_hdrs;
		uint16_t local_proto; /* punt-dispatch reads this */
	};
};

_Static_assert(sizeof(struct mnet_scratch) < MLIB_BUF_SCRATCH_SIZE,
	       "must fit within scratch space");

#endif // MOS_SCRATCH_H

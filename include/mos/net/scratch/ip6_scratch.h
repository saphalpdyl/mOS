/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_IP6_SCRATCH_H
#define MOS_IP6_SCRATCH_H
#include <stdint.h>

#include "mos/common.h"

/* https://en.wikipedia.org/wiki/List_of_IP_protocol_numbers */
#define MNET_IP_PROTO_TCP     6
#define MNET_IP_PROTO_UDP     17
#define MNET_IP_PROTO_IP6     41
#define MNET_IP_PROTO_ROUTING 43
#define MNET_IP_PROTO_FRAG    44
#define MNET_IP_PROTO_ESP     50
#define MNET_IP_PROTO_ICMP6   58
#define MNET_IP_PROTO_ETHER   143
#define MNET_IP_PROTO_NO_NEXT 59

#define MNET_IP6_ROUTING_TYPE_SRH 4

/*
 * Stores the offset from L3 hdr to the extension hdr
 * Future optimization: store 12-bit numbers (0-4095) which is more than enough for offsets
 */
struct __attribute__((packed)) mnet_ip6_ext_hdr_scratch {
	uint16_t ext_srh;  /* 43 */
	uint16_t ext_frag; /* 44 */

	uint8_t upper_proto;	  /* MNET_IP_PROTO_* */
	uint16_t ext_upper_proto; /* Byte offset of MNET_IP_PROTO_* */
};

#define MNET_IP6_DEFINE_EXT_SCRATCH_GET_SET(ext)                                \
	static __mos_always_inline uint32_t mnet_ip6_ext_hdr_scratch_get_##ext( \
		struct mnet_ip6_ext_hdr_scratch *s)                             \
	{                                                                       \
		return s->ext_##ext;                                            \
	}                                                                       \
	static __mos_always_inline void mnet_ip6_ext_hdr_scratch_set_##ext(     \
		struct mnet_ip6_ext_hdr_scratch *s, uint16_t off)               \
	{                                                                       \
		s->ext_##ext = s->ext_##ext ? s->ext_##ext : off;               \
	}

MNET_IP6_DEFINE_EXT_SCRATCH_GET_SET(srh)
MNET_IP6_DEFINE_EXT_SCRATCH_GET_SET(frag)
MNET_IP6_DEFINE_EXT_SCRATCH_GET_SET(upper_proto)

#endif // MOS_IP6_SCRATCH_H

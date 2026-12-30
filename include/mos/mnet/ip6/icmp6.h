/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_ICMP6_H
#define MOS_ICMP6_H

#include <stdint.h>

#include "mos/common.h"
#include "mos/mnet/ip6/ip6.h"
#include "mos/mnet/ip6/ip6_hdr.h"
#include "mos/mnet/scratch/ip6_scratch.h"
#include "mos/mnet/scratch/scratch.h"

#define MNET_ICMP6_TYPE_DST_UNREACHABLE 1
#define MNET_ICMP6_TYPE_PKT_TOO_BIG	2
#define MNET_ICMP6_TYPE_TIME_EXCD	3
#define MNET_ICMP6_TYPE_PARAM_PROB	4

#define MNET_ICMP6_TYPE_ECHO_REQ 128
#define MNET_ICMP6_TYPE_ECHO_REP 129

struct __attribute__((packed)) mnet_icmp6_header {
	uint8_t type;
	uint8_t code;
	uint16_t chksm;
};

struct __attribute__((packed)) mnet_icmp6_rewrite_header {
	uint8_t type;
	uint8_t code;
	uint16_t chksm;
	uint32_t _unused;
};

struct __attribute__((packed)) mnet_icmp6_echo_request_header {
	struct mnet_icmp6_header common_hdr;
	uint16_t identifier;
	uint16_t seq_number;
};

struct __attribute__((packed)) mnet_icmp6_parameter_problem_header {
	struct mnet_icmp6_header common_hdr;
	uint32_t ptr;
};

struct __mos_packed mnet_icmp6_pkt_too_big_header {
	struct mnet_icmp6_header common_hdr;
	uint32_t mtu;
};

struct __attribute__((packed)) mnet_icmp6_mos_body {
	uint64_t tx_timestamp;
};

/* Create ICMP6 packet leaving out the checksum for ip6-icmp-write node */
static __mos_always_inline int mnet_create_icmp6_echo_packet(struct mlib_buffer *buf,
							     mnet_ip6_t *dst_addr,
							     uint16_t seq_number,
							     uint16_t identifier)
{
	struct mnet_scratch *scratch = (void *)buf->scratch;
	struct mnet_ip6_header *ip6_hdr = mlib_buffer_get_data(buf);

	memcpy(ip6_hdr->da, dst_addr, sizeof(mnet_ip6_t));

	scratch->local_metadata.proto = MNET_IP_PROTO_ICMP6; /* To route through punt-dispatch */
	scratch->icmp.type =
		MNET_ICMP6_TYPE_ECHO_REQ; /* To route through icmp-write */

	struct mnet_icmp6_echo_request_header *echo_req_hdr =
		mlib_buffer_get_data_with_offset(buf, sizeof(struct mnet_ip6_header));

	echo_req_hdr->common_hdr.type = MNET_ICMP6_TYPE_ECHO_REQ;
	echo_req_hdr->common_hdr.code = 0;
	echo_req_hdr->seq_number = mos_htons(seq_number);
	echo_req_hdr->identifier = mos_htons(identifier);

	struct mnet_icmp6_mos_body *icmp6_echo_body = mlib_buffer_get_data_with_offset(
		buf,
		sizeof(struct mnet_ip6_header) + sizeof(struct mnet_icmp6_echo_request_header));
	icmp6_echo_body->tx_timestamp = MOS_TIME_NOW_NS();

	buf->data_len = sizeof(struct mnet_ip6_header) +
			sizeof(struct mnet_icmp6_echo_request_header) +
			sizeof(struct mnet_icmp6_mos_body);

	return 0;
}

#endif // MOS_ICMP6_H

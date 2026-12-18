/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_ICMP6_H
#define MOS_ICMP6_H

#include <stdint.h>

#define MNET_ICMP6_TYPE_DST_UNREACHABLE 1
#define MNET_ICMP6_TYPE_PKT_TOO_BIG	2
#define MNET_ICMP6_TYPE_TIME_EXCD	3
#define MNET_ICMP6_TYPE_PARAM_PROB	4

#define MNET_ICMP6_TYPE_ECHO_REQ 128
#define MNET_ICMP6_TYPE_ECHO_REP 129

struct __attribute__((packed)) icmp6_header {
	uint8_t type;
	uint8_t code;
	uint16_t chksm;
};

struct __attribute__((packed)) icmp6_rewrite_header {
	uint8_t type;
	uint8_t code;
	uint16_t chksm;
	uint32_t _unused;
};

struct __attribute__((packed)) icmp6_echo_request_header {
	struct icmp6_header common_hdr;
	uint16_t identifier;
	uint16_t seq_number;
};

#endif // MOS_ICMP6_H

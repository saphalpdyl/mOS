/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_IP6_H
#define MOS_IP6_H

#include <stdint.h>

#include "mos/common.h"

#define MNET_IP6_ADDR_SIZE 16

typedef uint8_t mnet_ip6_t[MNET_IP6_ADDR_SIZE];

static __mos_always_inline int mnet_ip6_is_link_local(const mnet_ip6_t ip6)
{
	/* 0xfe for the first bit and the first two bits of the second byte must be 10 to be a part
	 * of fe80::/10 (Link local prefix) */
	return (ip6[0] == 0xFE && (ip6[1] & 0xc0) == 0x80) ? 1 : 0;
}

static __mos_always_inline int mnet_ip6_is_multicast(const mnet_ip6_t ip6)
{
	return (ip6[0] == 0xFF) ? 1 : 0;
}

static __mos_always_inline int mnet_ip6_is_unicast(const mnet_ip6_t ip6)
{
	return !mnet_ip6_is_multicast(ip6);
}

#endif // MOS_IP6_H

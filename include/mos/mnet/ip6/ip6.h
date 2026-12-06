/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_IP6_H
#define MOS_IP6_H

#include <stdint.h>
#include <string.h>

#include "mos/common.h"
#include "mos/mnet/endian.h"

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

static __mos_always_inline uint64_t mnet_ip6_mask64(uint32_t bits)
{
	return bits ? ~0ULL << (64 - bits) : 0;
}

static __mos_always_inline void mnet_ip6_load(uint64_t *hi, uint64_t *lo, const mnet_ip6_t addr)
{
	memcpy(hi, addr, 8);
	memcpy(lo, addr + 8, 8);
}

/* hi/lo as loaded by mnet_ip6_load */
static __mos_always_inline void mnet_ip6_mask_u64(uint64_t *hi, uint64_t *lo, uint8_t prefix_len)
{
	if (prefix_len > 128)
		prefix_len = 128;

	uint32_t hi_bits = prefix_len > 64 ? 64 : prefix_len;
	uint32_t lo_bits = prefix_len > 64 ? prefix_len - 64 : 0;

	*hi &= mos_htonll(mnet_ip6_mask64(hi_bits));
	*lo &= mos_htonll(mnet_ip6_mask64(lo_bits));
}

static __mos_always_inline void mnet_ip6_mask(uint64_t *out_hi, uint64_t *out_lo,
					      const mnet_ip6_t addr, uint8_t prefix_len)
{
	mnet_ip6_load(out_hi, out_lo, addr);
	mnet_ip6_mask_u64(out_hi, out_lo, prefix_len);
}

#endif // MOS_IP6_H

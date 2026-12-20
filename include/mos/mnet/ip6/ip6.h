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

#define MNET_IP6_T_LOW_32_BITS(ip_addr) ((uint8_t *)&ip_addr[MNET_IP6_ADDR_SIZE - 4])

static const mnet_ip6_t MNET_IP6_UNSPECIFIED_ADDR = {0};
static const mnet_ip6_t MNET_IP6_MCAST_ALL_ROUTERS = {0xFF, 0x02, 0, 0, 0, 0, 0, 0,
						      0,    0,	  0, 0, 0, 0, 0, 0x02};
static const mnet_ip6_t MNET_IP6_MCAST_ALL_NODES = {0xFF, 0x02, 0, 0, 0, 0, 0, 0,
						    0,	  0,	0, 0, 0, 0, 0, 0x01};

static __mos_always_inline int mnet_ip6_is_link_local(const mnet_ip6_t ip6)
{
	/* 0xfe for the first bit and the first two bits of the second byte must be 10 to be a part
	 * of fe80::/10 (Link local prefix) */
	return (ip6[0] == 0xFE && (ip6[1] & 0xc0) == 0x80) ? 1 : 0;
}

static __mos_always_inline int mnet_ip6_is_unspecified(const mnet_ip6_t ip6)
{
	return memcmp(ip6, MNET_IP6_UNSPECIFIED_ADDR, sizeof(mnet_ip6_t)) == 0 ? 1 : 0;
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

/* Internet checksum (RFC 1071): adds len bytes to sum, high byte first */
static __mos_always_inline uint32_t mnet_csum_add(uint32_t sum, const uint8_t *p, uint32_t len)
{
	while (len > 1) {
		sum += ((uint32_t)p[0] << 8) | p[1];
		p += 2;
		len -= 2;
	}

	/* Odd byte left: high half of a word whose low half is 0 */
	if (len == 1)
		sum += (uint32_t)p[0] << 8;

	return sum;
}

/* Folds the carries into 16 bits and inverts */
static __mos_always_inline uint16_t mnet_csum_finish(uint32_t sum)
{
	while (sum > 0xFFFF)
		sum = (sum & 0xFFFF) + (sum >> 16);

	return (uint16_t)~sum;
}

#endif // MOS_IP6_H

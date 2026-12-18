/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_CHECKSUM_H
#define MOS_CHECKSUM_H

#include <stdint.h>

#include "mos/common.h"

static __mos_always_inline uint32_t mnet_csum_add(uint32_t sum, const uint8_t *p, uint32_t len)
{
	while (len > 1) {
		sum += ((uint32_t)p[0] << 8) | p[1];
		p += 2;
		len -= 2;
	}

	if (len == 1) // Odd byte
		sum += (uint32_t)p[0] << 8;

	return sum;
}

static __mos_always_inline uint16_t mnet_csum_finish(uint32_t sum)
{
	while (sum > 0xFFFF)
		sum = (sum & 0xFFFF) + (sum >> 16);

	return (uint16_t)~sum;
}

#endif // MOS_CHECKSUM_H

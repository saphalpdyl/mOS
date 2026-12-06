/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_HASH_H
#define MOS_HASH_H
#include <stdint.h>
#include <string.h>

#include "mos/common.h"
#include "mos/mnet/ip6/ip6.h"

#define MNET_FIB_HASH_SEED 0xFFF

static __mos_always_inline __attribute__((target("sse4.2"))) uint32_t
mnet_fib_hash_gen(uint32_t crc, const uint64_t *meta, const uint64_t *hi, const uint64_t *lo)
{
	uint32_t next_seed = (uint32_t)__builtin_ia32_crc32di(crc, *meta);
	next_seed = (uint32_t)__builtin_ia32_crc32di(next_seed, *hi);
	return (uint32_t)__builtin_ia32_crc32di(next_seed, *lo);
}

#endif // MOS_HASH_H

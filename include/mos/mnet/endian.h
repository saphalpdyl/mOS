/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_ENDIAN_H
#define MOS_ENDIAN_H

/*
 * I just didn't want dependency with <arpa/inet.h>
 * UPDATE: I later added the dep but I used mos_* everywhere by then.
 *
 */

#include <stdint.h>

#include "mos/common.h"

#if !defined(__BYTE_ORDER__)
#error "mos: __BYTE_ORDER__ is not defined"
#endif

#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
static __mos_always_inline uint16_t mos_ntohs(uint16_t n)
{
	return __builtin_bswap16(n);
}

static __mos_always_inline uint32_t mos_ntohl(uint32_t n)
{
	return __builtin_bswap32(n);
}

static __mos_always_inline uint16_t mos_htons(uint16_t h)
{
	return __builtin_bswap16(h);
}

static __mos_always_inline uint32_t mos_htonl(uint32_t h)
{
	return __builtin_bswap32(h);
}

static __mos_always_inline uint64_t mos_ntohll(uint64_t n)
{
	return __builtin_bswap64(n);
}

static __mos_always_inline uint64_t mos_htonll(uint64_t h)
{
	return __builtin_bswap64(h);
}

#elif __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__

static __mos_always_inline uint16_t mos_ntohs(uint16_t n)
{
	return n;
}

static __mos_always_inline uint32_t mos_ntohl(uint32_t n)
{
	return n;
}

static __mos_always_inline uint16_t mos_htons(uint16_t h)
{
	return h;
}

static __mos_always_inline uint32_t mos_htonl(uint32_t h)
{
	return h;
}

static __mos_always_inline uint64_t mos_ntohll(uint64_t n)
{
	return n;
}

static __mos_always_inline uint64_t mos_htonll(uint64_t h)
{
	return h;
}
#else
#error "mos: unsupported byte order"
#endif

#endif // MOS_ENDIAN_H

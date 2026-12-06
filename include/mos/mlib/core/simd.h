/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_SIMD_H
#define MOS_SIMD_H

#include <stdint.h>

#include "mos/common.h"

typedef uint32_t mlib_u32x8 __attribute__((vector_size(32)));
typedef uint32_t mlib_u32x4 __attribute__((vector_size(16)));
typedef uint32_t mlib_u32x16 __attribute__((vector_size(64)));
typedef float mlib_f32x8 __attribute__((vector_size(32)));
typedef float mlib_f32x4 __attribute__((vector_size(16)));
typedef int mlib_i32x16 __attribute__((vector_size(64)));

static __mos_always_inline uint32_t mlib_u32x8_eq_mask(const uint32_t *v, uint32_t x)
{
#if defined(__AVX2__)
	mlib_u32x8 a;
	__builtin_memcpy(&a, v, sizeof(a));
	/*
	 * a == x compares and sets all the bits of the lane to either 0 or 1
	 * movmskps256 then takes the MSB of each lane (basically the answer)
	 * and returns a bitmask
	 */
	return (uint32_t)__builtin_ia32_movmskps256((mlib_f32x8)(a == x));

#elif defined(__SSE2__)

	mlib_u32x4 lo, hi;
	__builtin_memcpy(&lo, v, sizeof(lo));
	__builtin_memcpy(&hi, v + 4, sizeof(hi));
	uint32_t m_lo = (uint32_t)__builtin_ia32_movmskps((mlib_f32x4)(lo == x));
	uint32_t m_hi = (uint32_t)__builtin_ia32_movmskps((mlib_f32x4)(hi == x));

	return m_lo | (m_hi << 4);

#else

	uint32_t m = 0;
	for (int i = 0; i < 8; i++) {
		m = m | (uint32_t)(v[i] == x) << i;
	}
	return m;

#endif
}

static __mos_always_inline uint32_t mlib_u32x16_eq_mask(const uint32_t *v, uint32_t x)
{

#if defined(__AVX512F__) && defined(__AVX512DQ__) && (defined(__GNUC__) || defined(__clang__))

	mlib_u32x16 a;
	__builtin_memcpy(&a, v, sizeof(a));

#if defined(__clang__)
	/* 0x0 means the predicate: mmintrin equivalent -> _MM_CMPINT_EQ*/
	return (uint32_t)__builtin_ia32_cmpd512_mask((mlib_i32x16)a, (mlib_i32x16){0} + (int32_t)x,
						     0x0, -1);
#else
	return (uint32_t)__builtin_ia32_pcmpeqd512_mask((mlib_i32x16)a,
							(mlib_i32x16){0} + (int32_t)x, -1);
#endif

#else
	uint32_t lo = mlib_u32x8_eq_mask(v, x);
	uint32_t hi = mlib_u32x8_eq_mask(v + 8, x);

	return lo | (hi << 8);
#endif
}

#endif // MOS_SIMD_H

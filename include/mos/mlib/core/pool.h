/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_LIB_POOL_H
#define MOS_LIB_POOL_H

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "mos/common.h"

/*
 * Generic fixed-capacity pool of `type`, referenced by index.
 * idx_invalid == 0: slot 0 is reserved, indexes start at 1.
 * idx_invalid != 0: indexes start at 0; idx_invalid must be >= capacity (e.g. UINT32_MAX).
 * Check against name##_IDX_INVALID, never a bare 0.
 *
 * Usage:
 *	.h:	MLIB_POOL_DECLARE(mnet_adj_pool, struct mnet_adj, MLIB_POOL_IDX_INVALID)
 *	.c:	MLIB_POOL_DEFINE(mnet_adj_pool, struct mnet_adj)
 */

#define MLIB_POOL_IDX_INVALID 0

#define MLIB_POOL_DECLARE(name, type, idx_invalid)                                           \
	static const uint32_t name##_IDX_INVALID __attribute__((unused)) = (idx_invalid);    \
	/* First handed-out index */                                                         \
	static const uint32_t name##_IDX_FIRST __attribute__((unused)) = (idx_invalid) == 0; \
                                                                                             \
	struct __attribute__((aligned(64))) name {                                           \
		type *elts;                                                                  \
		uint32_t *free_idxs;                                                         \
		uint32_t n_total; /* slots, including a reserved slot 0 */                   \
		uint32_t n_free;                                                             \
	};                                                                                   \
                                                                                             \
	int name##_init(struct name *pool, uint32_t n_total);                                \
	int name##_destroy(struct name *pool);                                               \
	int name##_alloc(struct name *pool);                                                 \
	int name##_free(struct name *pool, uint32_t idx);                                    \
	int name##_alloc_batch(struct name *pool, uint32_t *idx_buf, size_t count);          \
	int name##_free_batch(struct name *pool, const uint32_t *idx_buf, size_t count);     \
                                                                                             \
	static __mos_always_inline __attribute__((used)) type *name##_get(struct name *pool, \
									  uint32_t idx)      \
	{                                                                                    \
		return &pool->elts[idx];                                                     \
	}

#define MLIB_POOL_DEFINE(name, type)                                                              \
	int name##_init(struct name *pool, uint32_t n_total)                                      \
	{                                                                                         \
		if (!pool)                                                                        \
			return -EINVAL;                                                           \
                                                                                                  \
		memset(pool, 0, sizeof(*pool));                                                   \
                                                                                                  \
		/* Must fit the int returned by alloc, and stay below a non-zero invalid idx */   \
		if (n_total == 0 || n_total >= INT32_MAX)                                         \
			return -EINVAL;                                                           \
		if (name##_IDX_INVALID != 0 && n_total > name##_IDX_INVALID)                      \
			return -EINVAL;                                                           \
		n_total += name##_IDX_FIRST;                                                      \
                                                                                                  \
		pool->free_idxs = malloc((size_t)n_total * sizeof(*pool->free_idxs));             \
		if (!pool->free_idxs)                                                             \
			return -ENOMEM;                                                           \
                                                                                                  \
		/* aligned_alloc needs the size rounded up to the alignment */                    \
		size_t bytes = (size_t)n_total * sizeof(type);                                    \
		bytes = (bytes + MLIB_CACHE_LINE_SIZE - 1) & ~((size_t)MLIB_CACHE_LINE_SIZE - 1); \
		pool->elts = aligned_alloc(MLIB_CACHE_LINE_SIZE, bytes);                          \
		if (!pool->elts) {                                                                \
			free(pool->free_idxs);                                                    \
			pool->free_idxs = NULL;                                                   \
			return -ENOMEM;                                                           \
		}                                                                                 \
                                                                                                  \
		/* Reverse order, so the first alloc returns _IDX_FIRST */                        \
		uint32_t n_usable = n_total - name##_IDX_FIRST;                                   \
		for (uint32_t i = 0; i < n_usable; i++)                                           \
			pool->free_idxs[i] = n_total - 1 - i;                                     \
                                                                                                  \
		/* Pre-fault */                                                                   \
		memset(pool->elts, 0, bytes);                                                     \
                                                                                                  \
		pool->n_total = n_total;                                                          \
		pool->n_free = n_usable;                                                          \
                                                                                                  \
		return 0;                                                                         \
	}                                                                                         \
                                                                                                  \
	int name##_destroy(struct name *pool)                                                     \
	{                                                                                         \
		if (!pool)                                                                        \
			return -EINVAL;                                                           \
                                                                                                  \
		free(pool->free_idxs);                                                            \
		free(pool->elts);                                                                 \
		memset(pool, 0, sizeof(*pool));                                                   \
                                                                                                  \
		return 0;                                                                         \
	}                                                                                         \
                                                                                                  \
	int name##_alloc(struct name *pool)                                                       \
	{                                                                                         \
		if (!pool)                                                                        \
			return -EINVAL;                                                           \
                                                                                                  \
		if (pool->n_free == 0)                                                            \
			return -ENOMEM;                                                           \
                                                                                                  \
		uint32_t idx = pool->free_idxs[--pool->n_free];                                   \
		memset(&pool->elts[idx], 0, sizeof(type));                                        \
                                                                                                  \
		return (int)idx;                                                                  \
	}                                                                                         \
                                                                                                  \
	int name##_free(struct name *pool, uint32_t idx)                                          \
	{                                                                                         \
		if (!pool)                                                                        \
			return -EINVAL;                                                           \
                                                                                                  \
		if (idx < name##_IDX_FIRST || idx >= pool->n_total)                               \
			return -EINVAL;                                                           \
                                                                                                  \
		if (pool->n_free == pool->n_total - name##_IDX_FIRST)                             \
			return -EINVAL;                                                           \
                                                                                                  \
		pool->free_idxs[pool->n_free++] = idx;                                            \
                                                                                                  \
		return 0;                                                                         \
	}                                                                                         \
                                                                                                  \
	int name##_alloc_batch(struct name *pool, uint32_t *idx_buf, size_t count)                \
	{                                                                                         \
		int allocated_n = 0;                                                              \
		for (size_t i = 0; i < count; i++) {                                              \
			int idx = name##_alloc(pool);                                             \
			if (idx < 0)                                                              \
				return allocated_n;                                               \
                                                                                                  \
			idx_buf[allocated_n++] = (uint32_t)idx;                                   \
		}                                                                                 \
                                                                                                  \
		return allocated_n;                                                               \
	}                                                                                         \
                                                                                                  \
	int name##_free_batch(struct name *pool, const uint32_t *idx_buf, size_t count)           \
	{                                                                                         \
		int n_failed = 0;                                                                 \
		for (size_t i = 0; i < count; i++) {                                              \
			if (name##_free(pool, idx_buf[i]) != 0)                                   \
				n_failed++;                                                       \
		}                                                                                 \
                                                                                                  \
		return n_failed;                                                                  \
	}

#endif // MOS_LIB_POOL_H

/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include <errno.h>
#include <stdint.h>
#include <string.h>

#include "mos/mlib/core/pool.h"

#include "test_common.h"

struct item {
	uint64_t a;
	uint32_t b;
};

MLIB_POOL_DECLARE(item_pool, struct item, MLIB_POOL_IDX_INVALID)
MLIB_POOL_DEFINE(item_pool, struct item)

/* Zero-based variant */
MLIB_POOL_DECLARE(zitem_pool, struct item, UINT32_MAX)
MLIB_POOL_DEFINE(zitem_pool, struct item)

#define N 4

TEST(test_generic_pool_init_rejects_bad_args)
{
	struct item_pool pool;

	CHECK(item_pool_init(NULL, N) == -EINVAL);

	memset(&pool, 0xAB, sizeof(pool));
	CHECK(item_pool_init(&pool, 0) == -EINVAL);
	CHECK(pool.elts == NULL);
	CHECK(pool.free_idxs == NULL);
	CHECK(pool.n_free == 0);

	CHECK(item_pool_destroy(&pool) == 0);
}

TEST(test_generic_pool_alloc_never_returns_zero)
{
	struct item_pool pool;
	CHECK(item_pool_init(&pool, N) == 0);
	CHECK(((uintptr_t)pool.elts % MLIB_CACHE_LINE_SIZE) == 0);

	int seen[N + 1] = {0};
	for (int i = 0; i < N; i++) {
		int idx = item_pool_alloc(&pool);
		CHECK(idx > 0 && idx <= N);
		if (idx > 0 && idx <= N)
			seen[idx]++;
	}
	for (int i = 1; i <= N; i++)
		CHECK(seen[i] == 1);

	CHECK(item_pool_alloc(&pool) == -ENOMEM);
	CHECK(item_pool_destroy(&pool) == 0);
}

TEST(test_generic_pool_first_alloc_is_one)
{
	struct item_pool pool;
	CHECK(item_pool_init(&pool, N) == 0);
	CHECK(item_pool_alloc(&pool) == 1);
	CHECK(item_pool_alloc(&pool) == 2);
	CHECK(item_pool_destroy(&pool) == 0);
}

TEST(test_generic_pool_free_and_reuse_zeroes)
{
	struct item_pool pool;
	CHECK(item_pool_init(&pool, N) == 0);

	int idx = item_pool_alloc(&pool);
	item_pool_get(&pool, idx)->a = 0xDEAD;
	item_pool_get(&pool, idx)->b = 7;

	CHECK(item_pool_free(&pool, idx) == 0);
	CHECK(item_pool_alloc(&pool) == idx);
	CHECK(item_pool_get(&pool, idx)->a == 0);
	CHECK(item_pool_get(&pool, idx)->b == 0);

	CHECK(item_pool_destroy(&pool) == 0);
}

TEST(test_generic_pool_free_rejects_bad_idx)
{
	struct item_pool pool;
	CHECK(item_pool_init(&pool, N) == 0);

	CHECK(item_pool_free(&pool, MLIB_POOL_IDX_INVALID) == -EINVAL);
	CHECK(item_pool_free(&pool, N + 1) == -EINVAL);
	/* Nothing allocated: freeing a valid index would overflow the free stack */
	CHECK(item_pool_free(&pool, 1) == -EINVAL);

	CHECK(item_pool_destroy(&pool) == 0);
}

TEST(test_generic_pool_batch)
{
	struct item_pool pool;
	CHECK(item_pool_init(&pool, N) == 0);

	uint32_t idxs[N + 2];
	CHECK(item_pool_alloc_batch(&pool, idxs, N + 2) == N);
	CHECK(pool.n_free == 0);

	CHECK(item_pool_free_batch(&pool, idxs, N) == 0);
	CHECK(pool.n_free == N);

	CHECK(item_pool_destroy(&pool) == 0);
}

TEST(test_generic_pool_zero_based)
{
	struct zitem_pool pool;
	CHECK(zitem_pool_init(&pool, N) == 0);
	CHECK(pool.n_free == N);

	/* Hands out 0..N-1 in order */
	for (int i = 0; i < N; i++)
		CHECK(zitem_pool_alloc(&pool) == i);
	CHECK(zitem_pool_alloc(&pool) == -ENOMEM);

	CHECK(zitem_pool_free(&pool, 0) == 0);
	CHECK(zitem_pool_free(&pool, N) == -EINVAL);
	CHECK(zitem_pool_free(&pool, zitem_pool_IDX_INVALID) == -EINVAL);
	CHECK(zitem_pool_alloc(&pool) == 0);

	CHECK(zitem_pool_destroy(&pool) == 0);
}

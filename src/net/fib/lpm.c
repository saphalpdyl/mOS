/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/net/fib/lpm.h"

#include <errno.h>

#include "mos/lib/core/log.h"
#include "mos/net/fib/hash.h"

void mnet_fib_lpm_hash_table_init(struct mnet_fib_lpm_hash_table *table)
{
	memset(table, 0, sizeof(struct mnet_fib_lpm_hash_table));
}

int mnet_fib_lpm_insert_into_bucket(struct mnet_fib_lpm_hash_table *table, uint32_t key,
				    uint64_t meta, uint64_t hi, uint64_t lo, uint32_t lko_idx)
{
	struct mnet_fib_lpm_hash_value *bucket = table->buckets[key % MNET_LPM_HASH_BUCKET_N];
	for (int i = 0; i < MNET_LPM_HASH_BUCKET_SIZE; i++) {
		struct mnet_fib_lpm_hash_value *e = &bucket[i];
		if (!mnet_fib_lpm_hash_value_is_occupied(e->meta) ||
		    ((e->addr_hi ^ hi) | (e->addr_lo ^ lo) | (e->meta ^ meta)) == 0) {
			bucket[i] = (struct mnet_fib_lpm_hash_value){
				.addr_hi = hi,
				.addr_lo = lo,
				.meta = meta,
				.lko_idx = lko_idx,
			};

			return 0;
		}
	}

	return -ENOBUFS;
}

int mnet_fib_lpm_search_in_bucket(struct mnet_fib_lpm_hash_table *table, uint32_t *lko_idx,
				  uint32_t key, uint64_t meta, uint64_t hi, uint64_t lo)
{
	struct mnet_fib_lpm_hash_value *bucket = table->buckets[key % MNET_LPM_HASH_BUCKET_N];
	for (int i = 0; i < MNET_LPM_HASH_BUCKET_SIZE; i++) {
		struct mnet_fib_lpm_hash_value *e = &bucket[i];
		/* No short-circuiting chained AND that can cause branch mispredictions */
		if (((e->addr_hi ^ hi) | (e->addr_lo ^ lo) | (e->meta ^ meta)) == 0) {
			// found match
#ifndef NDEBUG
			if (!lko_idx) {
				MLIB_LOG_ERR("lko_idx is null; its supposed to be passed as a "
					     "reference");
				return -1;
			}
#endif
			*lko_idx = e->lko_idx;
			return i;
		}
	}

	return -1;
}

int mnet_fib_lpm_remove_from_bucket(struct mnet_fib_lpm_hash_table *table, uint32_t key,
				    uint64_t meta, uint64_t hi, uint64_t lo)
{
	uint32_t lko_idx;
	int found_idx = mnet_fib_lpm_search_in_bucket(table, &lko_idx, key, meta, hi, lo);

	if (found_idx < 0)
		return -1;

	struct mnet_fib_lpm_hash_value *bucket = table->buckets[key % MNET_LPM_HASH_BUCKET_N];
	void *ele = &bucket[found_idx];
	memset(ele, 0, sizeof(struct mnet_fib_lpm_hash_value));

	return 0;
}

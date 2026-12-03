/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/net/fib/lpm.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "mos/lib/core/log.h"
#include "mos/net/fib/hash.h"
#include "mos/net/fib/lko.h"

static struct mnet_fib_lpm_hash_table_active_prefix *alloc_active_prefix(void)
{
	/* sizeof is a multiple of the alignment, as aligned_alloc requires */
	struct mnet_fib_lpm_hash_table_active_prefix *ap =
		aligned_alloc(MLIB_CACHE_LINE_SIZE, sizeof(*ap));
	if (ap)
		memset(ap, 0, sizeof(*ap));
	return ap;
}

int mnet_fib_lpm_hash_table_init(struct mnet_fib_lpm_hash_table *table)
{
	memset(table, 0, sizeof(struct mnet_fib_lpm_hash_table));
	table->active_prefix = alloc_active_prefix();
	if (!table->active_prefix)
		return -ENOMEM;

	return 0;
}

static __mos_always_inline uint32_t create_tag_from_key(uint32_t key)
{
	return key | 0x80000000;
}

void mnet_fib_lpm_hash_table_free(struct mnet_fib_lpm_hash_table *table)
{
	free(table->active_prefix);
	memset(table, 0, sizeof(struct mnet_fib_lpm_hash_table));
}

/* On failure the old list stays in place */
static int recalculate_active_prefixes_arr(struct mnet_fib_lpm_hash_table *table)
{
	struct mnet_fib_lpm_hash_table_active_prefix *new_prefix = alloc_active_prefix();
	if (!new_prefix)
		return -ENOMEM;

	/* Longest first: lookup stops at the first hit */
	for (int i = MNET_LPM_N_PREFIX_LENS - 1; i >= 0; i--) {
		if (table->prefix_counters[i] > 0) {
			new_prefix->active_prefixes[new_prefix->n_active_prefixes] = (uint8_t)i;
			new_prefix->n_active_prefixes++;
		}
	}

	struct mnet_fib_lpm_hash_table_active_prefix *old_prefix = table->active_prefix;
	table->active_prefix = new_prefix;

	/* TODO: defer the free once workers read this concurrently */
	free(old_prefix);

	return 0;
}

int mnet_fib_lpm_insert_into_bucket(struct mnet_fib_lpm_hash_table *table, uint32_t key,
				    uint64_t meta, uint64_t hi, uint64_t lo, uint32_t lko_idx)
{
	/* Only fetching the tags */
	mnet_fib_lpm_hash_bucket_t *bucket = &table->buckets[key & (MNET_LPM_HASH_BUCKET_N - 1)];
	int empty = -1;

	/* Scan the whole bucket: an existing copy can sit after a hole left by a remove */
	uint32_t want = create_tag_from_key(key);
	for (int i = 0; i < MNET_LPM_HASH_BUCKET_SIZE; i++) {
		uint32_t *tag = &bucket->tags[i];

		if (empty < 0 && bucket->tags[i] == 0) {
			empty = i;
		}

		if (*tag == want) {
			struct mnet_fib_lpm_hash_value *e = &bucket->entries[i];
			/* If found a match, return */
			if (((e->addr_hi ^ hi) | (e->addr_lo ^ lo) | (e->meta ^ meta)) == 0) {
				e->lko_idx = lko_idx;
				return 0;
			}
		}
	}

	if (empty < 0)
		return -ENOBUFS;

	/* If not found a match, and a slot is empty, add*/
	bucket->entries[empty] = (struct mnet_fib_lpm_hash_value){
		.addr_hi = hi,
		.addr_lo = lo,
		.meta = meta,
		.lko_idx = lko_idx,
	};
	bucket->tags[empty] = create_tag_from_key(key);

	uint8_t prefix_len = mnet_fib_lpm_get_prefix_from_meta(&meta);

	/* Update only on actual change i.e. when counter goes from 0(inactive) to 1(active) */
	if (table->prefix_counters[prefix_len]++ == 0 &&
	    recalculate_active_prefixes_arr(table) != 0) {
		/* Roll back: a route missing from the active list would never be found */
		table->prefix_counters[prefix_len]--;
		bucket->tags[empty] = 0x0;
		memset(&bucket->entries[empty], 0, sizeof(struct mnet_fib_lpm_hash_value));

		return -ENOMEM;
	}

	return 0;
}

int mnet_fib_lpm_search_in_bucket(struct mnet_fib_lpm_hash_table *table, uint32_t *lko_idx,
				  uint32_t key, uint64_t meta, uint64_t hi, uint64_t lo)
{
	mnet_fib_lpm_hash_bucket_t *bucket = &table->buckets[key & (MNET_LPM_HASH_BUCKET_N - 1)];
	uint32_t want = create_tag_from_key(key);
	int empty = -1;
	for (int i = 0; i < MNET_LPM_HASH_BUCKET_SIZE; i++) {
		uint32_t *tag = &bucket->tags[i]; // Fetches one cache containing all tags

		if (empty < -1 && bucket->tags[i] == 0) {
			empty = i;
		}

		if (*tag == want) {
			struct mnet_fib_lpm_hash_value *e = &bucket->entries[i];
			/* No short-circuiting chained AND that can cause branch mispredictions */
			if (((e->addr_hi ^ hi) | (e->addr_lo ^ lo) | (e->meta ^ meta)) == 0) {
#ifndef NDEBUG
				if (!lko_idx) {
					MLIB_LOG_ERR(
						"lko_idx is null; its supposed to be passed as a "
						"reference");
					return -1;
				}
#endif
				*lko_idx = e->lko_idx;
				return i;
			}
		}
	}

	*lko_idx = mnet_fib_lko_pool_IDX_INVALID;
	return -1;
}

int mnet_fib_lpm_remove_from_bucket(struct mnet_fib_lpm_hash_table *table, uint32_t key,
				    uint64_t meta, uint64_t hi, uint64_t lo)
{
	uint32_t lko_idx;
	int found_idx = mnet_fib_lpm_search_in_bucket(table, &lko_idx, key, meta, hi, lo);

	if (found_idx < 0)
		return -1;

	mnet_fib_lpm_hash_bucket_t *bucket = &table->buckets[key & (MNET_LPM_HASH_BUCKET_N - 1)];
	void *ele = &bucket->entries[found_idx];
	memset(ele, 0, sizeof(struct mnet_fib_lpm_hash_value));

	bucket->tags[found_idx] = 0x0;

	/* If the rebuild fails the stale length only costs an extra probe */
	uint8_t prefix_len = mnet_fib_lpm_get_prefix_from_meta(&meta);
	if (--table->prefix_counters[prefix_len] == 0)
		recalculate_active_prefixes_arr(table);

	return 0;
}

/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/mnet/fib/lpm.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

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
	MOS_RCU_MARK_UNSAFE_OKAY();

	memset(table, 0, sizeof(struct mnet_fib_lpm_hash_table));

	/* Precompute the hi and low mask*/
	for (int prefix_len = 0; prefix_len < MNET_LPM_N_PREFIX_LENS; prefix_len++) {
		uint32_t hi_bits = prefix_len > 64 ? 64 : prefix_len;
		uint32_t lo_bits = prefix_len > 64 ? prefix_len - 64 : 0;

		/* Precompute the network order too */
		table->hi_mask[prefix_len] = mos_ntohll(mnet_ip6_mask64(hi_bits));
		table->lo_mask[prefix_len] = mos_ntohll(mnet_ip6_mask64(lo_bits));
	}

	MOS_RCU_UNSAFE_STORE(table->active_prefix, alloc_active_prefix());

	if (!MOS_RCU_UNSAFE_LOAD(table->active_prefix))
		return -ENOMEM;

	return 0;
}

void mnet_fib_lpm_hash_table_free(struct mnet_fib_lpm_hash_table *table)
{
	MOS_RCU_MARK_UNSAFE_OKAY();

	/* No readers left: retired lists can go without a grace period */
	mnet_fib_lpm_hash_table_reclaim(table);
	free(MOS_RCU_UNSAFE_LOAD(table->active_prefix));
	memset(table, 0, sizeof(struct mnet_fib_lpm_hash_table));
}

/* On failure the old list stays in place */
static int recalculate_active_prefixes_arr(struct mnet_fib_lpm_hash_table *table)
{
	MOS_RCU_MARK_UNSAFE_OKAY();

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

	/* Save for retiring */
	struct mnet_fib_lpm_hash_table_active_prefix *old_prefix =
		MOS_RCU_LOAD(table->active_prefix);

	/* Retires the old prefix and assigns the new one */
	MOS_RCU_STORE(table->active_prefix, new_prefix);

	old_prefix->retired_next = table->retired_nexts;
	table->retired_nexts = old_prefix;

	return 0;
}

/* C-core only */
int mnet_fib_lpm_insert_into_bucket(struct mnet_fib_lpm_hash_table *table, uint32_t key,
				    uint64_t meta, uint64_t hi, uint64_t lo, uint32_t lko_idx)
{

	/* Only fetching the tags */
	mnet_fib_lpm_hash_bucket_t *bucket = &table->buckets[key & (MNET_LPM_HASH_BUCKET_N - 1)];
	int empty = -1;

	/* Scan the whole bucket: an existing copy can sit after a hole left by a remove */
	uint32_t want = create_tag_from_key(key);
	for (int i = 0; i < MNET_LPM_HASH_BUCKET_SIZE; i++) {

		MOS_RCU_MARK_UNSAFE_OKAY();

		uint32_t tag = MOS_RCU_UNSAFE_LOAD(bucket->tags[i]);

		if (empty < 0 && MOS_RCU_UNSAFE_LOAD(bucket->tags[i]) == 0) {
			empty = i;
		}

		if (tag == want) {
			struct mnet_fib_lpm_hash_value *e = &bucket->entries[i];
			/* If found a match, return */
			if (((e->addr_hi ^ hi) | (e->addr_lo ^ lo) | (e->meta ^ meta)) == 0) {
				MOS_RCU_STORE(e->lko_idx, lko_idx);
				// e->lko_idx = lko_idx;
				return 0;
			}
		}
	}

	if (empty < 0)
		return -ENOBUFS;

	uint8_t prefix_len = mnet_fib_lpm_get_prefix_from_meta(&meta);
	if (table->prefix_counters[prefix_len]++ == 0 &&
	    /* TODO: Mark move to ccore */
	    recalculate_active_prefixes_arr(table) != 0) {
		/* Roll back: a route missing from the active list would never be found */
		table->prefix_counters[prefix_len]--;
		return -ENOMEM;
	}

	/* If not found a match, and a slot is empty, add*/
	bucket->entries[empty] = (struct mnet_fib_lpm_hash_value){
		.addr_hi = hi,
		.addr_lo = lo,
		.meta = meta,
		.lko_idx = MOS_RCU_AS_VAL(lko_idx),
	};

	MOS_RCU_STORE(bucket->tags[empty], create_tag_from_key(key));

	return 0;
}

/* C-core only */
int mnet_fib_lpm_remove_from_bucket(struct mnet_fib_lpm_hash_table *table, uint32_t key,
				    uint64_t meta, uint64_t hi, uint64_t lo)
{
	uint32_t lko_idx;
	int found_idx = mnet_fib_lpm_search_in_bucket(table, &lko_idx, key, meta, hi, lo);

	if (found_idx < 0)
		return -ENONET;

	mnet_fib_lpm_hash_bucket_t *bucket = &table->buckets[key & (MNET_LPM_HASH_BUCKET_N - 1)];

	/* TODO: Create a RETIRED bit inside tag that blocks insert */
	/* If the rebuild fails the stale length only costs an extra probe */
	uint8_t prefix_len = mnet_fib_lpm_get_prefix_from_meta(&meta);

	/* The route is gone for new lookups */
	MOS_RCU_STORE(bucket->tags[found_idx], 0x0);

	if (--table->prefix_counters[prefix_len] == 0 &&
	    recalculate_active_prefixes_arr(table) != 0) {
		return -ENOMEM;
	}

	return 0;
}

void mnet_fib_lpm_hash_table_reclaim(struct mnet_fib_lpm_hash_table *table)
{
	struct mnet_fib_lpm_hash_table_active_prefix *p = table->retired_nexts;
	while (p) {
		struct mnet_fib_lpm_hash_table_active_prefix *next_p = p->retired_next;
		free(p);
		p = next_p;
	}

	table->retired_nexts = NULL;
}

/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_LPM_H
#define MOS_LPM_H

/* Needs to be a power-of-two */
#define MNET_LPM_HASH_BUCKET_N	  128
#define MNET_LPM_HASH_BUCKET_SIZE 8   /* Max values per bucket */
#define MNET_LPM_N_PREFIX_LENS	  129 /* /0 to /128 */

_Static_assert((MNET_LPM_HASH_BUCKET_N & (MNET_LPM_HASH_BUCKET_N - 1)) == 0,
	       "LPM bucket count must be a power-of-two.");

#include <stdint.h>

#include "mos/lib/core/log.h"
#include "mos/net/ip6/ip6.h"

/*
 * Hash-table based lookup instead of Tries based on the reasoning that most routes cluster
 * around specific prefixes (/64, /32, /128). Mask & search on that prefix as a key until we
 * find a match.
 */

struct mnet_fib_lpm_hash_value {
	uint64_t addr_hi;
	uint64_t addr_lo;
	// uint32_t fib_idx;
	// uint8_t prefix_len;
	uint64_t meta;

	uint32_t lko_idx;
};

_Static_assert(__alignof(struct mnet_fib_lpm_hash_value) == 8, "");
_Static_assert(sizeof(struct mnet_fib_lpm_hash_value) == 32, "");

static __mos_always_inline uint64_t mnet_fib_lpm_hash_value_is_occupied(uint64_t meta)
{
	return meta >> 63;
}

// Fixed size (the loop always runs 8 times; easy to unroll and do SIMD on)
typedef struct __attribute__((aligned(MLIB_CACHE_LINE_SIZE))) {
	/* tags have to fit inside cache line*/
	uint32_t tags[MNET_LPM_HASH_BUCKET_SIZE];

	struct mnet_fib_lpm_hash_value entries[MNET_LPM_HASH_BUCKET_SIZE];
} mnet_fib_lpm_hash_bucket_t;

struct __attribute__((aligned(MLIB_CACHE_LINE_SIZE))) mnet_fib_lpm_hash_table_active_prefix {
	uint8_t active_prefixes[MNET_LPM_N_PREFIX_LENS]; /* longest first */
	uint8_t n_active_prefixes;
};

struct __attribute__((aligned(MLIB_CACHE_LINE_SIZE))) mnet_fib_lpm_hash_table {
	mnet_fib_lpm_hash_bucket_t buckets[MNET_LPM_HASH_BUCKET_N];
	/* indexes the prefixes; prefixes with non-zero */
	uint32_t prefix_counters[MNET_LPM_N_PREFIX_LENS];
	struct mnet_fib_lpm_hash_table_active_prefix *active_prefix;
};

_Static_assert(__alignof(struct mnet_fib_lpm_hash_table) == MLIB_CACHE_LINE_SIZE, "");

static __mos_always_inline uint64_t mnet_fib_lpm_gen_meta(uint32_t fib_index, uint8_t prefix_len)
{
	return prefix_len | ((uint64_t)fib_index << 32) | ((uint64_t)1 << 63);
}

static __mos_always_inline uint8_t mnet_fib_lpm_get_prefix_from_meta(uint64_t *meta)
{
#ifndef NDEBUG
	if (!meta) {
		MLIB_LOG_ERR("meta should be a reference not a NULL pointer");
		return 0;
	}
#endif

	return (uint8_t)*meta;
}

/*
 * Insert into hash table bucket; hi & lo must be that of a masked prefix
 */
int mnet_fib_lpm_insert_into_bucket(struct mnet_fib_lpm_hash_table *table, uint32_t key,
				    uint64_t meta, uint64_t hi, uint64_t lo, uint32_t lko_idx);

int mnet_fib_lpm_search_in_bucket(struct mnet_fib_lpm_hash_table *table, uint32_t *lko_idx,
				  uint32_t key, uint64_t meta, uint64_t hi, uint64_t lo);

int mnet_fib_lpm_remove_from_bucket(struct mnet_fib_lpm_hash_table *table, uint32_t key,
				    uint64_t meta, uint64_t hi, uint64_t lo);

/* Returns 0 or -ENOMEM */
int mnet_fib_lpm_hash_table_init(struct mnet_fib_lpm_hash_table *table);
void mnet_fib_lpm_hash_table_free(struct mnet_fib_lpm_hash_table *table);

#endif // MOS_LPM_H

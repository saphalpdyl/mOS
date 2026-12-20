/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_LPM_H
#define MOS_LPM_H

#include "mos/mlib/core/log.h"
#include "mos/mlib/core/probe.h"
#include "mos/mlib/core/rcu.h"
#include "mos/mlib/core/simd.h"
#include "mos/mnet/fib/hash.h"
#include "mos/mnet/fib/lko.h"
#include "mos/mnet/ip6/ip6_hdr.h"

/* Needs to be a power-of-two */
#define MNET_LPM_HASH_BUCKET_N	  131072
#define MNET_LPM_HASH_BUCKET_SIZE 16  /* Max values per bucket */
#define MNET_LPM_N_PREFIX_LENS	  129 /* /0 to /128 */

_Static_assert((MNET_LPM_HASH_BUCKET_N & (MNET_LPM_HASH_BUCKET_N - 1)) == 0,
	       "LPM bucket count must be a power-of-two.");

#include <stdint.h>

#include "mos/mlib/core/log.h"
#include "mos/mnet/ip6/ip6.h"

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

	MOS_RCU(uint32_t) lko_idx;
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
	MOS_RCU(uint32_t) tags[MNET_LPM_HASH_BUCKET_SIZE];

	struct mnet_fib_lpm_hash_value entries[MNET_LPM_HASH_BUCKET_SIZE];
} mnet_fib_lpm_hash_bucket_t;

struct __attribute__((aligned(MLIB_CACHE_LINE_SIZE))) mnet_fib_lpm_hash_table_active_prefix {
	uint8_t active_prefixes[MNET_LPM_N_PREFIX_LENS]; /* longest first */
	uint8_t n_active_prefixes;

	struct mnet_fib_lpm_hash_table_active_prefix *retired_next;
};

struct __attribute__((aligned(MLIB_CACHE_LINE_SIZE))) mnet_fib_lpm_hash_table {
	/* Precomputed masks for all prefixes in network order */
	uint64_t hi_mask[MNET_LPM_N_PREFIX_LENS];
	uint64_t lo_mask[MNET_LPM_N_PREFIX_LENS];

	mnet_fib_lpm_hash_bucket_t buckets[MNET_LPM_HASH_BUCKET_N];
	/* indexes the prefixes; prefixes with non-zero */
	uint32_t prefix_counters[MNET_LPM_N_PREFIX_LENS];
	MOS_RCU(struct mnet_fib_lpm_hash_table_active_prefix *) active_prefix;

	/* No-RCU because only ccore writes/reads to/from it */
	struct mnet_fib_lpm_hash_table_active_prefix *retired_nexts;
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

static __mos_always_inline uint32_t create_tag_from_key(uint32_t key)
{
	return key | 0x80000000;
}

/* Requires synchronization: called by both d-core and c-core */
static __mos_always_inline int mnet_fib_lpm_search_in_bucket(struct mnet_fib_lpm_hash_table *table,
							     uint32_t *lko_idx, const uint32_t key,
							     const uint64_t meta, const uint64_t hi,
							     const uint64_t lo)
{
	mnet_fib_lpm_hash_bucket_t *bucket = &table->buckets[(key & (MNET_LPM_HASH_BUCKET_N - 1))];
	uint32_t want = create_tag_from_key(key);

	// AVX/SSE2
	uint32_t mask;
	{
		MOS_RCU_MARK_UNSAFE_OKAY();

		/*
		 * x86 reads each aligned 4-byte tag whole and never reorders load. Any mix of old
		 * and new tags are safe. An old tag's entry stays intact until the quiescent state
		 * anyway. It's unsafe because its not expressible in C's memory model.
		 *
		 * The fence stops the compiler from reordering.
		 */
		mask = mlib_u32x16_eq_mask(MOS_RCU_UNSAFE_LOAD_ARR(bucket->tags), want);
		__atomic_thread_fence(__ATOMIC_ACQUIRE);
	}
	while (mask) {
		int i = __builtin_ctz(mask);

		struct mnet_fib_lpm_hash_value *e = &bucket->entries[i];
		if (((e->addr_hi ^ hi) | (e->addr_lo ^ lo) | (e->meta ^ meta)) == 0) {

#ifndef NDEBUG
			if (!lko_idx) {
				MLIB_LOG_ERR("lko_idx is null; its supposed to be passed as a "
					     "reference");
				return -1;
			}
#endif
			*lko_idx = MOS_RCU_LOAD(e->lko_idx);
			return i;
		}

		mask &= mask - 1;
	}

	*lko_idx = mnet_fib_lko_table_IDX_INVALID;
	return -1;
}

int mnet_fib_lpm_remove_from_bucket(struct mnet_fib_lpm_hash_table *table, uint32_t key,
				    uint64_t meta, uint64_t hi, uint64_t lo);

/* Returns 0 or -ENOMEM */
int mnet_fib_lpm_hash_table_init(struct mnet_fib_lpm_hash_table *table);
void mnet_fib_lpm_hash_table_free(struct mnet_fib_lpm_hash_table *table);
void mnet_fib_lpm_hash_table_reclaim(struct mnet_fib_lpm_hash_table *table);

#define MNET_FIB_LOOKUP_WIDTH 4 /* Quad loop */
static __mos_always_inline void mnet_fib_lookup_xn(struct mnet_fib_lpm_hash_table *route_table,
						   const uint32_t *fib_idx,
						   struct mnet_ip6_header **hdr, uint32_t *lko_idx,
						   int n)
{
	uint64_t hi[MNET_FIB_LOOKUP_WIDTH];
	uint64_t lo[MNET_FIB_LOOKUP_WIDTH];
	uint64_t meta[MNET_FIB_LOOKUP_WIDTH];
	uint32_t key[MNET_FIB_LOOKUP_WIDTH];

	uint64_t da_hi[MNET_FIB_LOOKUP_WIDTH];
	uint64_t da_lo[MNET_FIB_LOOKUP_WIDTH];

	uint32_t pending = (1u << n) - 1;

	for (int k = 0; k < n; k++) {
		lko_idx[k] = mnet_fib_lko_table_IDX_INVALID;
		mnet_ip6_load(&da_hi[k], &da_lo[k], hdr[k]->da);
	}

	MLIB_PROBE_BEGIN(MLIB_PROBE_FIB_SEARCH);

	/* Acquire the pointer once, so that RCU can safely replace the active_prefix ptr without
	 * the loop re-accessing it everytime */
	struct mnet_fib_lpm_hash_table_active_prefix *active_prefix =
		MOS_RCU_LOAD(route_table->active_prefix);

	for (int i = 0; i < active_prefix->n_active_prefixes; i++) {
		for (int j = 0; j < n; j++) {
			const uint8_t prefix_len = active_prefix->active_prefixes[i];
			meta[j] = mnet_fib_lpm_gen_meta(fib_idx[j], prefix_len);

			const uint64_t hi_mask = route_table->hi_mask[prefix_len];
			const uint64_t lo_mask = route_table->lo_mask[prefix_len];

			hi[j] = da_hi[j] & hi_mask;
			lo[j] = da_lo[j] & lo_mask;

			key[j] = mnet_fib_hash_gen(MNET_FIB_HASH_SEED, &meta[j], &hi[j], &lo[j]);
			__builtin_prefetch(
				&route_table->buckets[(key[j] & (MNET_LPM_HASH_BUCKET_N - 1))], 0,
				2);
		}

		for (int j = 0; j < n; j++) {
			uint32_t found;
			// if (lko_idx[j] != mnet_fib_lko_table_IDX_INVALID)
			//	continue;
			// table->buckets[(key & (MNET_LPM_HASH_BUCKET_N - 1))]

			mnet_fib_lpm_search_in_bucket(route_table, &found, key[j], meta[j], hi[j],
						      lo[j]);
			lko_idx[j] =
				lko_idx[j] == mnet_fib_lko_table_IDX_INVALID ? found : lko_idx[j];

			/* On hit: set j bit on complete to 0 */
			pending &= ~((uint32_t)(found != mnet_fib_lko_table_IDX_INVALID) << j);
		}

		if (pending == 0)
			break;
	}
	MLIB_PROBE_END(MLIB_PROBE_FIB_SEARCH, n);
}

#endif // MOS_LPM_H

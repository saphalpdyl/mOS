/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include <stdlib.h>

#include "mos/mnet/fib/hash.h"
#include "mos/mnet/fib/lko.h"
#include "mos/mnet/fib/lpm.h"
#include "mos/mnet/ip6/ip6.h"

#include "test_common.h"

/* Heap, not stack: the table is far bigger than the default stack */
static struct mnet_fib_lpm_hash_table *table_alloc(void)
{
	struct mnet_fib_lpm_hash_table *t = aligned_alloc(MLIB_CACHE_LINE_SIZE, sizeof(*t));
	CHECK(t != NULL);
	return t;
}

static void table_destroy(struct mnet_fib_lpm_hash_table *t)
{
	mnet_fib_lpm_hash_table_free(t);
	free(t);
}

TEST(test_hash_table_init_and_hash_output)
{
	struct mnet_fib_lpm_hash_table *table = table_alloc();
	mnet_fib_lpm_hash_table_init(table);

	/* Represents 2001:db8::1/32 */
	mnet_ip6_t ip_addr = {0x20, 0x01, 0x0D, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x01};
	uint8_t prefix_length = 32;
	uint32_t fib_idx = 0;

	uint64_t meta = mnet_fib_lpm_gen_meta(fib_idx, prefix_length);
	CHECK(meta == 0x8000000000000020);

	uint64_t hi, lo;
	mnet_ip6_mask(&hi, &lo, ip_addr, prefix_length);
	uint32_t key = mnet_fib_hash_gen(0xFFF, &meta, &hi, &lo);

	CHECK(key == 2711498982);

	mnet_fib_lpm_insert_into_bucket(table, key, meta, hi, lo, 1);

	table_destroy(table);
}

TEST(test_is_occupied_hi_bit_in_meta)
{
	uint64_t val = 0x8000000000000FDD;
	CHECK(mnet_fib_lpm_hash_value_is_occupied(val) == 1);
}

TEST(test_lookup_single_value)
{
	/* Represents 2001:db8::/32 */
	mnet_ip6_t ip_addr = {0x20, 0x01, 0x0D, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x00};
	uint8_t prefix_length = 32;
	uint32_t fib_idx = 0;

	uint64_t meta = mnet_fib_lpm_gen_meta(fib_idx, prefix_length);
	CHECK(meta == 0x8000000000000020);

	struct mnet_fib_lpm_hash_table *table = table_alloc();
	mnet_fib_lpm_hash_table_init(table);

	uint64_t hi, lo;
	mnet_ip6_mask(&hi, &lo, ip_addr, prefix_length);

	uint32_t key = mnet_fib_hash_gen(0xFFF, &meta, &hi, &lo);
	CHECK(mnet_fib_lpm_insert_into_bucket(table, key, meta, hi, lo, 291) == 0);

	// ----

	/* Represents 2001:db8::ffed */
	mnet_ip6_t ip_addr_2 = {0x20, 0x01, 0x0D, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xED};

	uint64_t hi2, lo2;
	mnet_ip6_mask(&hi2, &lo2, ip_addr_2, 128);

	uint64_t meta2 = mnet_fib_lpm_gen_meta(0, 128);
	uint32_t key_for_128 = mnet_fib_hash_gen(0xFFF, &meta2, &hi2, &lo2);

	uint32_t lko_idx;
	CHECK(mnet_fib_lpm_search_in_bucket(table, &lko_idx, key_for_128, meta2, hi2, lo2) < 0);

	// --- second try with the correct prefix = 32

	uint64_t hi3, lo3;
	mnet_ip6_mask(&hi3, &lo3, ip_addr_2, 32);

	uint64_t meta3 = mnet_fib_lpm_gen_meta(0, 32);
	uint32_t key_for_32 = mnet_fib_hash_gen(0xFFF, &meta3, &hi3, &lo3);

	CHECK(mnet_fib_lpm_search_in_bucket(table, &lko_idx, key_for_32, meta3, hi3, lo3) == 0);
	CHECK(lko_idx == 291);
	table_destroy(table);
}
TEST(test_lookup_different_fib_misses)
{
	struct mnet_fib_lpm_hash_table *table = table_alloc();
	mnet_fib_lpm_hash_table_init(table);

	mnet_ip6_t addr = {0x20, 0x01, 0x0D, 0xB8};
	uint64_t hi, lo;
	mnet_ip6_mask(&hi, &lo, addr, 32);

	uint64_t meta0 = mnet_fib_lpm_gen_meta(0, 32);
	uint64_t meta1 = mnet_fib_lpm_gen_meta(1, 32);
	uint32_t key0 = mnet_fib_hash_gen(0xFFF, &meta0, &hi, &lo);
	uint32_t key1 = mnet_fib_hash_gen(0xFFF, &meta1, &hi, &lo);

	CHECK(mnet_fib_lpm_insert_into_bucket(table, key0, meta0, hi, lo, 5) == 0);

	uint32_t lko_idx = 0;
	CHECK(mnet_fib_lpm_search_in_bucket(table, &lko_idx, key1, meta1, hi, lo) < 0);
	/* Same bucket, different FIB in meta: must still miss */
	CHECK(mnet_fib_lpm_search_in_bucket(table, &lko_idx, key0, meta1, hi, lo) < 0);
	CHECK(mnet_fib_lpm_search_in_bucket(table, &lko_idx, key0, meta0, hi, lo) >= 0);
	CHECK(lko_idx == 5);
	table_destroy(table);
}

TEST(test_bucket_full)
{
	struct mnet_fib_lpm_hash_table *table = table_alloc();
	mnet_fib_lpm_hash_table_init(table);

	mnet_ip6_t addr = {0x20, 0x01, 0x0D, 0xB8};
	uint64_t hi, lo;
	mnet_ip6_load(&hi, &lo, addr);

	/* Same key forces the same bucket */
	uint32_t key = 42;
	for (uint32_t i = 0; i < MNET_LPM_HASH_BUCKET_SIZE; i++)
		CHECK(mnet_fib_lpm_insert_into_bucket(table, key, mnet_fib_lpm_gen_meta(i, 128), hi,
						      lo, i + 1) == 0);

	CHECK(mnet_fib_lpm_insert_into_bucket(table, key,
					      mnet_fib_lpm_gen_meta(MNET_LPM_HASH_BUCKET_SIZE, 128),
					      hi, lo, 99) == -ENOBUFS);

	for (uint32_t i = 0; i < MNET_LPM_HASH_BUCKET_SIZE; i++) {
		uint32_t lko_idx = 0;
		CHECK(mnet_fib_lpm_search_in_bucket(table, &lko_idx, key,
						    mnet_fib_lpm_gen_meta(i, 128), hi, lo) >= 0);
		CHECK(lko_idx == i + 1);
	}

	/* Neighbouring bucket untouched */
	uint32_t lko_idx = 0;
	CHECK(mnet_fib_lpm_search_in_bucket(table, &lko_idx, key + 1, mnet_fib_lpm_gen_meta(0, 128),
					    hi, lo) < 0);
	table_destroy(table);
}

TEST(test_remove_and_reinsert)
{
	struct mnet_fib_lpm_hash_table *table = table_alloc();
	mnet_fib_lpm_hash_table_init(table);

	mnet_ip6_t addr = {0x20, 0x01, 0x0D, 0xB8, 0x00, 0x01};
	uint64_t hi, lo;
	mnet_ip6_mask(&hi, &lo, addr, 48);
	uint64_t meta = mnet_fib_lpm_gen_meta(0, 48);
	uint32_t key = mnet_fib_hash_gen(0xFFF, &meta, &hi, &lo);
	uint32_t lko_idx = 0;

	CHECK(mnet_fib_lpm_remove_from_bucket(table, key, meta, hi, lo) < 0);

	CHECK(mnet_fib_lpm_insert_into_bucket(table, key, meta, hi, lo, 7) == 0);
	CHECK(mnet_fib_lpm_remove_from_bucket(table, key, meta, hi, lo) == 0);
	CHECK(mnet_fib_lpm_search_in_bucket(table, &lko_idx, key, meta, hi, lo) < 0);
	CHECK(mnet_fib_lpm_remove_from_bucket(table, key, meta, hi, lo) < 0);

	/* Freed slot is reused */
	for (uint32_t i = 0; i < MNET_LPM_HASH_BUCKET_SIZE; i++)
		CHECK(mnet_fib_lpm_insert_into_bucket(table, key, mnet_fib_lpm_gen_meta(i + 1, 48),
						      hi, lo, i + 1) == 0);
	CHECK(mnet_fib_lpm_remove_from_bucket(table, key, mnet_fib_lpm_gen_meta(3, 48), hi, lo) ==
	      0);
	CHECK(mnet_fib_lpm_insert_into_bucket(table, key, meta, hi, lo, 8) == 0);
	CHECK(mnet_fib_lpm_search_in_bucket(table, &lko_idx, key, meta, hi, lo) >= 0);
	CHECK(lko_idx == 8);
	table_destroy(table);
}

static void route(struct mnet_fib_lpm_hash_table *table, int add, uint8_t len, uint32_t lko)
{
	mnet_ip6_t addr = {0x20, 0x01, 0x0D, 0xB8, 0xAB, 0xCD};
	uint64_t hi, lo;
	mnet_ip6_mask(&hi, &lo, addr, len);
	uint64_t meta = mnet_fib_lpm_gen_meta(0, len);
	uint32_t key = mnet_fib_hash_gen(0xFFF, &meta, &hi, &lo);

	if (add)
		CHECK(mnet_fib_lpm_insert_into_bucket(table, key, meta, hi, lo, lko) == 0);
	else
		CHECK(mnet_fib_lpm_remove_from_bucket(table, key, meta, hi, lo) == 0);
}

TEST(test_active_prefixes_longest_first)
{
	struct mnet_fib_lpm_hash_table *table = table_alloc();
	CHECK(mnet_fib_lpm_hash_table_init(table) == 0);
	CHECK(MOS_RCU_LOAD(table->active_prefix)->n_active_prefixes == 0);

	route(table, 1, 32, 1);
	route(table, 1, 0, 2);
	route(table, 1, 128, 3);
	route(table, 1, 48, 4);

	struct mnet_fib_lpm_hash_table_active_prefix *ap = MOS_RCU_LOAD(table->active_prefix);
	CHECK(ap->n_active_prefixes == 4);
	CHECK(ap->active_prefixes[0] == 128);
	CHECK(ap->active_prefixes[1] == 48);
	CHECK(ap->active_prefixes[2] == 32);
	CHECK(ap->active_prefixes[3] == 0);

	route(table, 0, 48, 0);
	ap = MOS_RCU_LOAD(table->active_prefix);
	CHECK(ap->n_active_prefixes == 3);
	CHECK(ap->active_prefixes[1] == 32);

	table_destroy(table);
}

TEST(test_duplicate_insert_updates)
{
	struct mnet_fib_lpm_hash_table *table = table_alloc();
	CHECK(mnet_fib_lpm_hash_table_init(table) == 0);

	mnet_ip6_t addr = {0x20, 0x01, 0x0D, 0xB8};
	uint64_t hi, lo;
	mnet_ip6_mask(&hi, &lo, addr, 32);
	uint64_t meta = mnet_fib_lpm_gen_meta(0, 32);
	uint32_t key = mnet_fib_hash_gen(0xFFF, &meta, &hi, &lo);
	uint64_t other = mnet_fib_lpm_gen_meta(1, 32);

	/* [other, hole, route]: re-inserting route must not land in the hole */
	CHECK(mnet_fib_lpm_insert_into_bucket(table, key, other, hi, lo, 9) == 0);
	CHECK(mnet_fib_lpm_insert_into_bucket(table, key, mnet_fib_lpm_gen_meta(2, 32), hi, lo,
					      9) == 0);
	CHECK(mnet_fib_lpm_insert_into_bucket(table, key, meta, hi, lo, 1) == 0);
	CHECK(mnet_fib_lpm_remove_from_bucket(table, key, mnet_fib_lpm_gen_meta(2, 32), hi, lo) ==
	      0);

	CHECK(mnet_fib_lpm_insert_into_bucket(table, key, meta, hi, lo, 2) == 0);
	CHECK(table->prefix_counters[32] == 2);

	uint32_t lko_idx = 0;
	CHECK(mnet_fib_lpm_search_in_bucket(table, &lko_idx, key, meta, hi, lo) >= 0);
	CHECK(lko_idx == 2);

	CHECK(mnet_fib_lpm_remove_from_bucket(table, key, meta, hi, lo) == 0);
	CHECK(mnet_fib_lpm_search_in_bucket(table, &lko_idx, key, meta, hi, lo) < 0);

	table_destroy(table);
}

/* The precomputed masks must give exactly what insert's mnet_ip6_mask gives */
TEST(test_precomputed_masks_match_ip6_mask)
{
	struct mnet_fib_lpm_hash_table *table = table_alloc();
	CHECK(mnet_fib_lpm_hash_table_init(table) == 0);

	const mnet_ip6_t addrs[] = {
		{0x20, 0x01, 0x0d, 0xb8, 0x12, 0x34, 0x56, 0x78, 0x9a, 0xbc, 0xde, 0xf0, 0x11, 0x22,
		 0x33, 0x44},
		{0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
		 0xff, 0xff},
		{0x80, 0, 0, 0, 0, 0, 0, 0x01, 0x80, 0, 0, 0, 0, 0, 0, 0x01},
	};

	for (size_t a = 0; a < sizeof(addrs) / sizeof(addrs[0]); a++) {
		uint64_t da_hi, da_lo;
		mnet_ip6_load(&da_hi, &da_lo, addrs[a]);

		for (int len = 0; len < MNET_LPM_N_PREFIX_LENS; len++) {
			uint64_t want_hi, want_lo;
			mnet_ip6_mask(&want_hi, &want_lo, addrs[a], (uint8_t)len);

			CHECK((da_hi & table->hi_mask[len]) == want_hi);
			CHECK((da_lo & table->lo_mask[len]) == want_lo);
		}
	}

	/* Spot checks in wire order: /0 keeps nothing, /128 keeps everything */
	CHECK(table->hi_mask[0] == 0 && table->lo_mask[0] == 0);
	CHECK(table->hi_mask[128] == ~0ULL && table->lo_mask[128] == ~0ULL);
	CHECK(table->lo_mask[64] == 0);

	table_destroy(table);
}

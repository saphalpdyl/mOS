/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/mnet/ip6/ip6.h"

#include "test_common.h"

TEST(test_ip6_link_local)
{
	mnet_ip6_t fe80 = {0xFE, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFE, 0, 0, 0x02};
	mnet_ip6_t febf = {0xFE, 0xBF, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x01};
	mnet_ip6_t fec0 = {0xFE, 0xC0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x01};
	mnet_ip6_t global = {0x20, 0x01, 0x0D, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x01};

	CHECK(mnet_ip6_is_link_local(fe80) == 1);
	CHECK(mnet_ip6_is_link_local(febf) == 1);
	CHECK(mnet_ip6_is_link_local(fec0) == 0);
	CHECK(mnet_ip6_is_link_local(global) == 0);
}

TEST(test_ip6_multicast)
{
	mnet_ip6_t all_nodes = {0xFF, 0x02, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x01};
	mnet_ip6_t solicited = {0xFF, 0x02, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x01, 0xFF, 0, 0, 0x02};
	mnet_ip6_t link_local = {0xFE, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x01};
	mnet_ip6_t global = {0x20, 0x01, 0x0D, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x01};

	CHECK(mnet_ip6_is_multicast(all_nodes) == 1);
	CHECK(mnet_ip6_is_multicast(solicited) == 1);
	CHECK(mnet_ip6_is_multicast(link_local) == 0);
	CHECK(mnet_ip6_is_multicast(global) == 0);
}

TEST(test_ip6_unicast)
{
	mnet_ip6_t all_nodes = {0xFF, 0x02, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x01};
	mnet_ip6_t link_local = {0xFE, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x01};
	mnet_ip6_t global = {0x20, 0x01, 0x0D, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x01};

	CHECK(mnet_ip6_is_unicast(all_nodes) == 0);
	CHECK(mnet_ip6_is_unicast(link_local) == 1);
	CHECK(mnet_ip6_is_unicast(global) == 1);
}

static int mask_matches(const mnet_ip6_t addr, uint8_t len, const mnet_ip6_t expected)
{
	uint64_t hi, lo, exp_hi, exp_lo;
	mnet_ip6_mask(&hi, &lo, addr, len);
	memcpy(&exp_hi, expected, 8);
	memcpy(&exp_lo, expected + 8, 8);
	return hi == exp_hi && lo == exp_lo;
}

TEST(test_ip6_mask)
{
	mnet_ip6_t addr = {0x20, 0x01, 0x0D, 0xB8, 0x12, 0x34, 0x56, 0x78,
			   0x9A, 0xBC, 0xDE, 0xF0, 0x11, 0x22, 0x33, 0x44};

	mnet_ip6_t m0 = {0};
	mnet_ip6_t m19 = {0x20, 0x01, 0x00};
	mnet_ip6_t m32 = {0x20, 0x01, 0x0D, 0xB8};
	mnet_ip6_t m64 = {0x20, 0x01, 0x0D, 0xB8, 0x12, 0x34, 0x56, 0x78};
	mnet_ip6_t m65 = {0x20, 0x01, 0x0D, 0xB8, 0x12, 0x34, 0x56, 0x78, 0x80};

	CHECK(mask_matches(addr, 0, m0));
	CHECK(mask_matches(addr, 19, m19));
	CHECK(mask_matches(addr, 32, m32));
	CHECK(mask_matches(addr, 64, m64));
	CHECK(mask_matches(addr, 65, m65));
	CHECK(mask_matches(addr, 128, addr));
	CHECK(mask_matches(addr, 200, addr));
}

TEST(test_ip6_load_and_mask_u64)
{
	mnet_ip6_t addr = {0x20, 0x01, 0x0D, 0xB8, 0x12, 0x34, 0x56, 0x78,
			   0x9A, 0xBC, 0xDE, 0xF0, 0x11, 0x22, 0x33, 0x44};

	uint64_t hi, lo;
	mnet_ip6_load(&hi, &lo, addr);

	uint64_t exp_hi, exp_lo;
	memcpy(&exp_hi, addr, 8);
	memcpy(&exp_lo, addr + 8, 8);
	CHECK(hi == exp_hi && lo == exp_lo);

	/* Load once, mask per length */
	uint8_t lens[] = {65, 32, 19};
	for (size_t i = 0; i < sizeof(lens); i++) {
		uint64_t h = hi, l = lo, ref_h, ref_l;
		mnet_ip6_mask_u64(&h, &l, lens[i]);
		mnet_ip6_mask(&ref_h, &ref_l, addr, lens[i]);
		CHECK(h == ref_h && l == ref_l);
	}
}

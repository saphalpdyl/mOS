/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/net/ip6/ip6.h"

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

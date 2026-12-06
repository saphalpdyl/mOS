/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/mnet/ethernet/mac.h"

#include "test_common.h"

TEST(test_mac_equal)
{
	mnet_ether_mac_t mac1 = {0x02, 0x01, 0xF2, 0xFF, 0xFF, 0x00};
	mnet_ether_mac_t mac2 = {0x02, 0x01, 0xF2, 0xFF, 0xFF, 0x00};
	mnet_ether_mac_t mac3 = {0x03, 0x09, 0xFF, 0xFF, 0xFF, 0x0F};

	CHECK(mnet_ether_is_mac_equal(mac1, mac2) == 1);
	CHECK(mnet_ether_is_mac_equal(mac1, mac3) == 0);
}

TEST(test_mac_broadcast)
{
	mnet_ether_mac_t mac = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
	mnet_ether_mac_t mac2 = {0x02, 0x01, 0xF2, 0xFF, 0xFF, 0x00};

	CHECK(mnet_ether_is_mac_broadcast(mac) == 1);
	CHECK(mnet_ether_is_mac_broadcast(mac2) == 0);
}

TEST(test_mac_multicast)
{
	mnet_ether_mac_t mac1 = {0xF1, 0x01, 0xF2, 0xFF, 0xFF, 0x00};
	mnet_ether_mac_t mac2 = {0xFE, 0x23, 0xF2, 0x00, 0xFF, 0xFF};

	CHECK(mnet_ether_is_mac_multicast(mac1) == 1);
	CHECK(mnet_ether_is_mac_multicast(mac2) == 0);
}

TEST(test_mac_unicast)
{
	mnet_ether_mac_t mac1 = {0xF1, 0x01, 0xF2, 0xFF, 0xFF, 0x00};
	mnet_ether_mac_t mac2 = {0xFE, 0x23, 0xF2, 0x00, 0xFF, 0xFF};

	CHECK(mnet_ether_is_mac_unicast(mac1) == 0);
	CHECK(mnet_ether_is_mac_unicast(mac2) == 1);
}
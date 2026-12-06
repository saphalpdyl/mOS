/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_MAC_H
#define MOS_MAC_H

#include <stdint.h>
#include <string.h>

#include "mos/common.h"

#define MNET_MAC_ADDR_SIZE 6

typedef uint8_t mnet_ether_mac_t[MNET_MAC_ADDR_SIZE];

#define MNET_MAC_BROADCAST (mnet_ether_mac_t){0xff, 0xff, 0xff, 0xff, 0xff, 0xff}
#define MNET_MAC_UNSET	   (mnet_ether_mac_t){0x00, 0x00, 0x00, 0x00, 0x00, 0x0}

static __mos_always_inline int mnet_ether_is_mac_equal(const mnet_ether_mac_t dst_mac,
						       const mnet_ether_mac_t dev_mac)
{
	return (memcmp(dst_mac, dev_mac, MNET_MAC_ADDR_SIZE) == 0) ? 1 : 0;
}

static __mos_always_inline int mnet_ether_is_mac_broadcast(const mnet_ether_mac_t mac)
{
	return (memcmp(mac, MNET_MAC_BROADCAST, MNET_MAC_ADDR_SIZE) == 0) ? 1 : 0;
}

static __mos_always_inline int mnet_ether_is_mac_multicast(const mnet_ether_mac_t mac)
{
	/* Multicast MAC has the least-significant bit of the first octet set to 1 */
	return mac[0] & 0x01;
}

static __mos_always_inline int mnet_ether_is_mac_unicast(const mnet_ether_mac_t mac)
{
	return !mnet_ether_is_mac_multicast(mac);
}

static __mos_always_inline int mnet_ether_is_mac_unset(const mnet_ether_mac_t mac)
{
	return (memcmp(mac, MNET_MAC_UNSET, MNET_MAC_ADDR_SIZE) == 0) ? 1 : 0;
}

#endif // MOS_MAC_H

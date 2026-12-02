/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_INTERFACE_H
#define MOS_INTERFACE_H

#define MNET_MAX_INTERFACES 64

#include "mos/lib/core/buffer.h"
#include "mos/lib/core/pool.h"
#include "mos/net/ethernet/mac.h"

#include "ip6/ip6.h"

struct mnet_interface {
	uint32_t ifindex;
	uint32_t mtu;

	mnet_ether_mac_t mac;

	mnet_ip6_t *ip6_addrs;
	uint8_t *prefixes;
	uint32_t n_ip6_addrs;
};

/*
 * Zero-based: pool index == ifindex
 * TODO: move off the pool into a static array[MNET_MAX_INTERFACES] indexed by ifindex,
 * with a valid flag per slot (allows gaps). Fill it from the GLT setup, not from config.
 */
MLIB_POOL_DECLARE(mnet_interface_pool, struct mnet_interface, IFINDEX_UNSET)

#endif // MOS_INTERFACE_H

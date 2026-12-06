/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_ETHERNET_H
#define MOS_ETHERNET_H

#include <stdint.h>

#include "mos/mnet/ethernet/mac.h"

#define MNET_ETHER_TYPE_IP4 0x0800
#define MNET_ETHER_TYPE_IP6 0x86DD
#define MNET_ETHER_TYPE_ARP 0x0806

#define MNET_ETHER_HDR_SIZE 14

struct __attribute__((packed)) mnet_ethernet_header {
	mnet_ether_mac_t da;
	mnet_ether_mac_t sa;

	uint16_t ether_type;
};

_Static_assert(sizeof(struct mnet_ethernet_header) == MNET_ETHER_HDR_SIZE,
	       "ethernet header must be 14 bytes as per DIX Ethernet version 2");

#endif // MOS_ETHERNET_H

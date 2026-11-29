/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_CONFIG_H
#define MOS_CONFIG_H

#include <stdint.h>
#include <string.h>

#include "mos/lib/core/buffer.h"
#include "mos/net/ethernet/mac.h"
#include "mos/net/interface.h"
#include "mos/net/ip6/ip6.h"

struct mio_pcap_rx_config {
	const char *pcap_file_path;
	uint32_t ifindex;
};

struct mio_pcap_tx_config {
	const char *pcap_file_path;
	uint32_t ifindex;
};

struct mlib_interface_config {
	uint32_t ifindex;
	uint32_t mtu;

	mnet_ether_mac_t mac;

	mnet_ip6_t *ip6_addrs;
	uint32_t n_ip6_addrs;
};

struct mos_config {
	/* Node config */
	struct mio_pcap_rx_config pcap_rx;
	struct mio_pcap_tx_config pcap_tx;

	/* System config */
	struct mlib_interface_config interfaces[MNET_MAX_INTERFACES];
	uint32_t n_interfaces;
};

static __mos_always_inline int mos_config_init(struct mos_config *cfg)
{
	memset(cfg, 0, sizeof(struct mos_config));

	cfg->pcap_rx.ifindex = IFINDEX_UNSET;
	cfg->pcap_tx.ifindex = IFINDEX_UNSET;

	return 0;
}

#endif // MOS_CONFIG_H

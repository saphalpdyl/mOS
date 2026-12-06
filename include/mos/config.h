/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_CONFIG_H
#define MOS_CONFIG_H

#include <stdint.h>
#include <string.h>

#include "mos/mlib/core/buffer.h"
#include "mos/mnet/ethernet/mac.h"
#include "mos/mnet/fib/lko.h"
#include "mos/mnet/interface.h"
#include "mos/mnet/ip6/ip6.h"

struct mio_pcap_rx_config {
	const char *pcap_file_path;
	uint32_t ifindex;
};

struct mlib_interface_config {
	const char *name;
	uint8_t type; /* MNET_INTERFACE_TYPE_* */
	uint32_t ifindex;
	uint32_t mtu;

	mnet_ether_mac_t mac;

	mnet_ip6_t *ip6_addrs;
	uint8_t *prefixes;
	uint32_t n_ip6_addrs;

	/* TYPE_PORT only */
	const char *backend;
	const char *backend_args;
};

struct mnet_fib_lko_config_static {
	uint32_t index;
	const char *next_node;
	uint32_t next_type;
};

struct mnet_fib_adj_config_static {
	uint32_t lko_index;
	uint16_t ether_type;

	uint32_t ref_count;
	uint32_t tx_if;
	const char *next;

	uint8_t is_static_da;
	mnet_ether_mac_t far_da;
};

struct mnet_fib_seg6_config_static {
	uint32_t adj_index;
	uint32_t vrf_index;

	uint8_t behavior;

	uint32_t index;
};

struct mnet_fib_seg6_encap_config_static {
	uint8_t behavior;
	mnet_ip6_t encap_sa;

	mnet_ip6_t *sids;
	uint32_t n_sids;
};

struct mnet_fib_route_config_static {
	mnet_ip6_t ip6;
	uint8_t prefix_length;
	uint32_t fib_index;

	uint32_t lko_index;
};

struct mos_config {
	/* Node config */
	struct mio_pcap_rx_config pcap_rx;

	/* System config */

	/* Static config */
	struct mlib_interface_config interfaces[MNET_MAX_INTERFACES];
	uint32_t n_interfaces;

	struct mnet_fib_lko_config_static *static_lkos;
	uint32_t n_static_lkos;

	struct mnet_fib_adj_config_static *static_adjs;
	uint32_t n_static_adjs;

	struct mnet_fib_route_config_static *static_routes;
	uint32_t n_static_routes;

	struct mnet_fib_seg6_config_static *static_seg6_routes;
	uint32_t n_static_seg6_routes;

	struct mnet_fib_seg6_encap_config_static *static_seg6_encap_routes;
	uint32_t n_static_seg6_encap_routes;
};

static __mos_always_inline int mos_config_init(struct mos_config *cfg)
{
	memset(cfg, 0, sizeof(struct mos_config));

	cfg->pcap_rx.ifindex = IFINDEX_UNSET;

	return 0;
}

#endif // MOS_CONFIG_H

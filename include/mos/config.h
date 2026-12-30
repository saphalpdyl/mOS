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

struct mnet_fib_lko_config_static {
	uint32_t index;
	const char *next_node;
	uint32_t next_type;
};

struct mnet_fib_adj_config_static {
	uint32_t lko_index;
	uint16_t ether_type; /* host order; mapi swaps */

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

/* Hardcoded SA: draft-mcgrew-gcm-test-01, 2nd AES-128 case (spi 0000a5f8, 4-octet seq) */
// static const uint32_t hc_spi = 0x0000a5f8;
// static const uint8_t hc_key[16] = {0xfe, 0xff, 0xe9, 0x92, 0x86, 0x65, 0x73, 0x1c,
//				   0x6d, 0x6a, 0x8f, 0x94, 0x67, 0x30, 0x83, 0x08};
// static const uint8_t hc_salt[4] = {0xca, 0xfe, 0xba, 0xbe};

struct mnet_ipsec_sad_config_static {
	uint32_t index;
	/* Inbound: MNET_IPSEC_SA_SPI_BASE + slot. Outbound: the peer's SPI */
	uint32_t spi;
	uint8_t is_outbound;

	uint8_t key[16];
	uint8_t salt[4];
};

struct mos_config {
	/* Node config */
	struct mio_pcap_rx_config pcap_rx;

	/* System config */

	/* Static config */
	struct mnet_interface_config interfaces[MNET_MAX_INTERFACES];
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

	struct mnet_ipsec_sad_config_static *static_ipsec_sas;
	uint32_t n_static_ipsec_sas;
};

static __mos_always_inline int mos_config_init(struct mos_config *cfg)
{
	memset(cfg, 0, sizeof(struct mos_config));

	cfg->pcap_rx.ifindex = IFINDEX_UNSET;

	return 0;
}

#endif // MOS_CONFIG_H

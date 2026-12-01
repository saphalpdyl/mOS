/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_TEST_PCAP_COMMON_H
#define MOS_TEST_PCAP_COMMON_H

#include <stdint.h>
#include <string.h>

#include "mos/config.h"
#include "mos/lib/core/buffer_pool.h"
#include "mos/lib/graph/worker.h"

#define SETUP_WORKER(pcap_data)                                                  \
	struct mos_config config;                                                \
	struct mlib_pool pool;                                                   \
	struct mlib_worker worker;                                               \
	mnet_ether_mac_t if0_mac = {0x02, 0x00, 0x00, 0x00, 0x00, 0x02};         \
	mnet_ip6_t if0_ip6_addrs[2] = {                                          \
		{0xfe, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xfe, 0, 0, 0x02}, \
		{0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff}, \
	};                                                                       \
	mos_config_init(&config);                                                \
	config.interfaces[0].ifindex = 0;                                        \
	config.interfaces[0].mtu = 1500;                                         \
	memcpy(config.interfaces[0].mac, if0_mac, MNET_MAC_ADDR_SIZE);                \
	config.interfaces[0].ip6_addrs = if0_ip6_addrs;                          \
	config.interfaces[0].n_ip6_addrs = 2;                                    \
	config.n_interfaces = 1;                                                 \
	config.pcap_rx.pcap_file_path = MOS_TEST_DATA_DIR pcap_data;             \
	config.pcap_rx.ifindex = 0;                                              \
	config.pcap_tx.pcap_file_path = MOS_TEST_DATA_DIR "/out" pcap_data;      \
	config.pcap_tx.ifindex = 0;                                              \
	mlib_pool_init(&pool, MLIB_POOL_N);                                      \
	mlib_worker_init(&worker, &pool, &config)

#define CLEANUP_WORKER()           \
	mlib_worker_free(&worker); \
	mlib_pool_destroy(&pool)

uint32_t compare_pcaps(const char *in_path, const char *out_path);

#endif /* MOS_TEST_PCAP_COMMON_H */

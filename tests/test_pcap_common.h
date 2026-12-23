/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_TEST_PCAP_COMMON_H
#define MOS_TEST_PCAP_COMMON_H

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "mos/config.h"
#include "mos/mapi/mapi.h"
#include "mos/mctrl/lifecycle.h"
#include "mos/mlib/core/buffer_pool.h"
#include "mos/mlib/core/log.h"
#include "mos/mlib/graph/worker.h"
#include "mos/mnet/endian.h"
#include "mos/mnet/fib/lko.h"
#include "mos/mnet/ip6/icmp6.h"
#include "mos/mnet/ip6/ip6_hdr.h"

#define TEST_STATIC_CAP 4

/* Default route: 2001:db8::/32 -> lko 1 -> adj 1, back out if0 to the pcap sender */
#define TEST_NEIGH_MAC                             \
	{                                          \
		0x02, 0x00, 0x00, 0x00, 0x00, 0x01 \
	}

/*
 * Config only; tests may edit config / lkos / adjs / routes (capacity TEST_STATIC_CAP)
 * before START_WORKER().
 */
#define SETUP_CONFIG(pcap_data)                                                              \
	struct mos_config config;                                                            \
	struct mlib_pool pool;                                                               \
	struct mlib_worker worker;                                                           \
	mnet_ether_mac_t if0_mac = {0x02, 0x00, 0x00, 0x00, 0x00, 0x02};                     \
	mnet_ip6_t if0_ip6_addrs[2] = {                                                      \
		{0xfe, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xfe, 0, 0, 0x02},             \
		{0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff},             \
	};                                                                                   \
	mos_config_init(&config);                                                            \
	config.interfaces[0].name = "pcap0";                                                 \
	config.interfaces[0].type = MNET_INTERFACE_TYPE_PORT;                                \
	config.interfaces[0].backend = "pcap";                                               \
	config.interfaces[0].backend_args =                                                  \
		"rx=" MOS_TEST_DATA_DIR pcap_data ",tx=" MOS_TEST_DATA_DIR "/out" pcap_data; \
	config.interfaces[0].ifindex = 0;                                                    \
	config.interfaces[0].mtu = 1500;                                                     \
	memcpy(config.interfaces[0].mac, if0_mac, MNET_MAC_ADDR_SIZE);                       \
	config.interfaces[0].ip6_addrs = if0_ip6_addrs;                                      \
	config.interfaces[0].n_ip6_addrs = 2;                                                \
	config.n_interfaces = 1;                                                             \
	struct mnet_fib_lko_config_static lkos[TEST_STATIC_CAP] = {                          \
		{.index = 1, .next_type = MNET_FIB_LKO_ADJ},                                 \
	};                                                                                   \
	struct mnet_fib_adj_config_static adjs[TEST_STATIC_CAP] = {                          \
		{.lko_index = 1,                                                             \
		 .ether_type = 0x86DD,                                                       \
		 .tx_if = 0,                                                                 \
		 .is_static_da = 1,                                                          \
		 .far_da = TEST_NEIGH_MAC},                                                  \
	};                                                                                   \
	struct mnet_fib_route_config_static routes[TEST_STATIC_CAP] = {                      \
		{.ip6 = {0x20, 0x01, 0x0d, 0xb8},                                            \
		 .prefix_length = 32,                                                        \
		 .fib_index = 0,                                                             \
		 .lko_index = 1},                                                            \
	};                                                                                   \
	config.static_lkos = lkos;                                                           \
	config.n_static_lkos = 1;                                                            \
	config.static_adjs = adjs;                                                           \
	config.n_static_adjs = 1;                                                            \
	config.static_routes = routes;                                                       \
	config.n_static_routes = 1;

/* Tables first, then the worker on top of them. worker_res is the first failure, or 0 */
#define START_WORKER()                                                                      \
	mlib_pool_init(&pool, MLIB_POOL_N);                                                 \
	struct mlib_frame_pool frame_pool;                                                  \
	mlib_frame_pool_init(&frame_pool, MLIB_FRAME_POOL_N);                               \
	/* Too big for the stack: it holds every worker */                                  \
	struct mctrl_instance *mctrl = calloc(1, sizeof(*mctrl));                           \
	struct mlib_worker_global_data global_data = {.n_workers = 1};                      \
	int worker_res = mctrl ? mctrl_lifecycle_init(mctrl) : -ENOMEM;                     \
	/* Interfaces exist before any worker, which only opens its own keys */             \
	if (worker_res == 0)                                                                \
		worker_res = mnet_interface_global_open_all(                                \
			mctrl->glts_store.modules, config.interfaces, config.n_interfaces); \
	/* Static tables once, like main.c */                                               \
	if (worker_res == 0)                                                                \
		worker_res = mapi_apply_static_config(mctrl->glts_store.modules, &config);  \
	if (worker_res == 0)                                                                \
		worker_res = mlib_worker_init(&worker, &pool, &config, &frame_pool,         \
					      mctrl->glts_store.modules, &global_data, 0);

#define SETUP_WORKER(pcap_data)  \
	SETUP_CONFIG(pcap_data); \
	START_WORKER();          \
	(void)worker_res

/* Ports (keys, then each port once), worker, tables, then the pool their buffers came from.
 * Once every port is closed, every buffer must be back in the pool */
#define CLEANUP_WORKER()                                      \
	test_close_ports(&worker, mctrl->glts_store.modules); \
	CHECK(pool.n_free == MLIB_POOL_N);                    \
	mlib_worker_free(&worker);                            \
	mctrl_lifecycle_deinit(mctrl);                        \
	free(mctrl);                                          \
	mlib_frame_pool_destroy(&frame_pool);                 \
	mlib_pool_destroy(&pool)

/*
 * Stand-ins until the real built-in interfaces and teardown exist:
 * test_open_punt_standin: a "punt" port on the null backend, so interface-tx@punt resolves
 * test_close_ports: closes every worker key, then global_close on every port (flushes pcaps)
 */
int test_open_punt_standin(void **modules);
void test_close_ports(struct mlib_worker *worker, void **modules);

uint32_t compare_pcaps(const char *in_path, const char *out_path);

/* Reads frame n (0-based) of a pcap into buf; returns 0 or a negative errno */
int read_pcap_frame(const char *path, uint32_t n, struct mlib_buffer *buf);

/* Number of frames in a pcap, or a negative errno */
int count_pcap_frames(const char *path);

/* The pcap sender (2001:db8::1) and if0's global address (2001:db8::ff) */
extern const mnet_ip6_t test_sender_ip6;
extern const mnet_ip6_t test_mos_ip6;

/* An ICMPv6 message mOS built and sent back to the pcap sender */
struct test_icmp6_out {
	struct mnet_ip6_header *ip;
	struct mnet_icmp6_header *icmp;
	uint32_t icmp_len;
};

/*
 * Splits out frame buf into IPv6 + ICMPv6 and checks what every mOS-built ICMPv6 shares
 * (to the neighbor MAC, if0 -> sender, hop limit 63, valid checksum). -1 if not ICMPv6
 */
int test_parse_icmp6_out(struct mlib_buffer *buf, struct test_icmp6_out *o);

/* out_path holds exactly one ICMPv6 Parameter Problem with this code and pointer */
void test_check_param_problem(const char *out_path, uint8_t code, uint32_t ptr);

#endif /* MOS_TEST_PCAP_COMMON_H */

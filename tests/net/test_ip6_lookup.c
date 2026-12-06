/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include <string.h>

#include "mos/mlib/core/buffer.h"
#include "mos/mlib/graph/worker.h"
#include "mos/mnet/ethernet/ethernet.h"

#include "test_common.h"
#include "test_pcap_common.h"

/* ipv6_basic.pcap: 4 IPv6 frames to 2001:db8::2, ethernet dst = if0 */
#define PCAP	 "/ipv6_basic.pcap"
#define PCAP_OUT MOS_TEST_DATA_DIR "/out" PCAP
#define N_PKTS	 4

static const mnet_ether_mac_t other_neigh = {0x02, 0x00, 0x00, 0x00, 0x00, 0xaa};

/* Second lko/adj pair (lko 2 -> adj 2, far_da = other_neigh) */
#define ADD_SECOND_ADJ()                                                                      \
	do {                                                                                  \
		lkos[1] = (struct mnet_fib_lko_config_static){.index = 2,                     \
							      .next_type = MNET_FIB_LKO_ADJ}; \
		adjs[1] = adjs[0];                                                            \
		adjs[1].lko_index = 2;                                                        \
		memcpy(adjs[1].far_da, other_neigh, sizeof(other_neigh));                     \
		config.n_static_lkos = 2;                                                     \
		config.n_static_adjs = 2;                                                     \
	} while (0)

TEST(test_ip6_lookup_hit_goes_to_rewrite)
{
	SETUP_WORKER(PCAP);

	struct mlib_rte *lookup = find_rte_by_name(&worker, "ip6-lookup");
	struct mlib_rte *rewrite = find_rte_by_name(&worker, "ip6-rewrite");
	struct mlib_rte *drop = find_rte_by_name(&worker, "drop");
	CHECK(lookup && rewrite && drop);

	mlib_worker_run_once(&worker);

	CHECK(lookup->counter_calls == 1);
	CHECK(lookup->counter_packets == N_PKTS);
	CHECK(rewrite->counter_packets == N_PKTS);
	CHECK(drop->counter_packets == 0);

	CLEANUP_WORKER();
}

TEST(test_ip6_lookup_miss_drops)
{
	SETUP_CONFIG(PCAP);
	/* 2001:db9::/32 doesn't cover 2001:db8::2 */
	routes[0].ip6[3] = 0xb9;
	START_WORKER();
	CHECK(worker_res == 0);

	struct mlib_rte *lookup = find_rte_by_name(&worker, "ip6-lookup");
	struct mlib_rte *rewrite = find_rte_by_name(&worker, "ip6-rewrite");
	struct mlib_rte *drop = find_rte_by_name(&worker, "drop");

	mlib_worker_run_once(&worker);

	CHECK(lookup->counter_packets == N_PKTS);
	CHECK(rewrite->counter_calls == 0);
	CHECK(drop->counter_packets == N_PKTS);

	CLEANUP_WORKER();
}

TEST(test_ip6_lookup_other_fib_misses)
{
	SETUP_CONFIG(PCAP);
	/* Same prefix, but lookup only searches FIB 0 */
	routes[0].fib_index = 1;
	START_WORKER();
	CHECK(worker_res == 0);

	struct mlib_rte *rewrite = find_rte_by_name(&worker, "ip6-rewrite");
	struct mlib_rte *drop = find_rte_by_name(&worker, "drop");

	mlib_worker_run_once(&worker);

	CHECK(rewrite->counter_calls == 0);
	CHECK(drop->counter_packets == N_PKTS);

	CLEANUP_WORKER();
}

TEST(test_ip6_lookup_default_route)
{
	SETUP_CONFIG(PCAP);
	/* ::/0 only */
	memset(routes[0].ip6, 0, sizeof(routes[0].ip6));
	routes[0].prefix_length = 0;
	START_WORKER();
	CHECK(worker_res == 0);

	struct mlib_rte *rewrite = find_rte_by_name(&worker, "ip6-rewrite");
	struct mlib_rte *drop = find_rte_by_name(&worker, "drop");

	mlib_worker_run_once(&worker);

	CHECK(rewrite->counter_packets == N_PKTS);
	CHECK(drop->counter_packets == 0);

	CLEANUP_WORKER();
}

TEST(test_ip6_lookup_longest_prefix_wins)
{
	SETUP_CONFIG(PCAP);
	ADD_SECOND_ADJ();
	/* 2001:db8::2/128 -> lko 2, alongside 2001:db8::/32 -> lko 1 */
	routes[1] = routes[0];
	routes[1].ip6[15] = 0x02;
	routes[1].prefix_length = 128;
	routes[1].lko_index = 2;
	config.n_static_routes = 2;
	START_WORKER();
	CHECK(worker_res == 0);

	mlib_worker_run_once(&worker);
	CLEANUP_WORKER();

	CHECK(count_pcap_frames(PCAP_OUT) == N_PKTS);

	struct mlib_buffer buf;
	for (uint32_t i = 0; i < N_PKTS; i++) {
		CHECK(read_pcap_frame(PCAP_OUT, i, &buf) == 0);
		struct mnet_ethernet_header *eth = mlib_buffer_get_data(&buf);
		CHECK(memcmp(eth->da, other_neigh, sizeof(other_neigh)) == 0);
	}
}

TEST(test_ip6_lookup_shorter_prefix_when_longer_misses)
{
	SETUP_CONFIG(PCAP);
	ADD_SECOND_ADJ();
	/* 2001:db8:1::/48 -> lko 2 doesn't cover 2001:db8::2; /32 -> lko 1 does */
	routes[1] = routes[0];
	routes[1].ip6[5] = 0x01;
	routes[1].prefix_length = 48;
	routes[1].lko_index = 2;
	config.n_static_routes = 2;
	START_WORKER();
	CHECK(worker_res == 0);

	mlib_worker_run_once(&worker);
	CLEANUP_WORKER();

	const mnet_ether_mac_t neigh = TEST_NEIGH_MAC;
	struct mlib_buffer buf;
	for (uint32_t i = 0; i < N_PKTS; i++) {
		CHECK(read_pcap_frame(PCAP_OUT, i, &buf) == 0);
		struct mnet_ethernet_header *eth = mlib_buffer_get_data(&buf);
		CHECK(memcmp(eth->da, neigh, sizeof(neigh)) == 0);
	}
}

/* ipv6_hlim_mix.pcap: hop limits 0, 1, 2, 64, all to 2001:db8::2 */
#define HLIM_PCAP     "/ipv6_hlim_mix.pcap"
#define HLIM_PCAP_OUT MOS_TEST_DATA_DIR "/out" HLIM_PCAP

TEST(test_ip6_lookup_drops_expiring_hop_limit)
{
	SETUP_WORKER(HLIM_PCAP);

	struct mlib_rte *rewrite = find_rte_by_name(&worker, "ip6-rewrite");
	struct mlib_rte *drop = find_rte_by_name(&worker, "drop");

	mlib_worker_run_once(&worker);

	/* 0 and 1 would expire on this hop; 2 and 64 are forwarded */
	CHECK(drop->counter_packets == 2);
	CHECK(rewrite->counter_packets == 2);
	CHECK(pool.n_free == MLIB_POOL_N);

	CLEANUP_WORKER();

	CHECK(count_pcap_frames(HLIM_PCAP_OUT) == 2);

	struct mlib_buffer buf;
	const uint8_t want[] = {1, 63};
	for (uint32_t i = 0; i < 2; i++) {
		CHECK(read_pcap_frame(HLIM_PCAP_OUT, i, &buf) == 0);
		const uint8_t *d = mlib_buffer_get_data(&buf);
		CHECK(d[MNET_ETHER_HDR_SIZE + 7] == want[i]);
	}
}

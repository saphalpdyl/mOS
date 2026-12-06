/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include <string.h>

#include "mos/mlib/core/buffer.h"
#include "mos/mlib/graph/worker.h"
#include "mos/mnet/ethernet/ethernet.h"
#include "mos/mnet/ip6/ip6_hdr.h"

#include "test_common.h"
#include "test_pcap_common.h"

/* ipv6_basic.pcap: 4 IPv6 frames to 2001:db8::2, ethernet dst = if0 */
#define PCAP	 "/ipv6_basic.pcap"
#define PCAP_IN	 MOS_TEST_DATA_DIR PCAP
#define PCAP_OUT MOS_TEST_DATA_DIR "/out" PCAP
#define N_PKTS	 4

/* Hop limit is checked on its own; everything else must be untouched */
#define IP6_HLIM_OFF (MNET_ETHER_HDR_SIZE + 7)

static void check_ip6_untouched(const struct mlib_buffer *in, const struct mlib_buffer *out)
{
	CHECK(out->data_len == in->data_len);
	if (out->data_len != in->data_len)
		return;

	const uint8_t *a = mlib_buffer_get_data(in);
	const uint8_t *b = mlib_buffer_get_data(out);

	CHECK(memcmp(a + MNET_ETHER_HDR_SIZE, b + MNET_ETHER_HDR_SIZE,
		     IP6_HLIM_OFF - MNET_ETHER_HDR_SIZE) == 0);
	CHECK(memcmp(a + IP6_HLIM_OFF + 1, b + IP6_HLIM_OFF + 1, in->data_len - IP6_HLIM_OFF - 1) ==
	      0);
}

TEST(test_ip6_rewrite_counters)
{
	SETUP_WORKER(PCAP);

	struct mlib_rte *rewrite = find_rte_by_name(&worker, "ip6-rewrite");
	struct mlib_rte *tx = find_rte_by_name(&worker, "interface-tx@pcap0");
	struct mlib_rte *drop = find_rte_by_name(&worker, "drop");
	CHECK(rewrite && tx && drop);

	mlib_worker_run_once(&worker);

	CHECK(rewrite->counter_calls == 1);
	CHECK(rewrite->counter_packets == N_PKTS);
	CHECK(tx->counter_packets == N_PKTS);
	CHECK(drop->counter_packets == 0);
	CHECK(pool.n_free == MLIB_POOL_N);

	CLEANUP_WORKER();
}

TEST(test_ip6_rewrite_writes_ethernet_header)
{
	SETUP_WORKER(PCAP);
	mlib_worker_run_once(&worker);
	CLEANUP_WORKER();

	CHECK(count_pcap_frames(PCAP_OUT) == N_PKTS);

	const mnet_ether_mac_t neigh = TEST_NEIGH_MAC;
	struct mlib_buffer in, out;
	for (uint32_t i = 0; i < N_PKTS; i++) {
		CHECK(read_pcap_frame(PCAP_IN, i, &in) == 0);
		CHECK(read_pcap_frame(PCAP_OUT, i, &out) == 0);

		struct mnet_ethernet_header *eth = mlib_buffer_get_data(&out);
		CHECK(memcmp(eth->da, neigh, sizeof(neigh)) == 0);
		CHECK(memcmp(eth->sa, if0_mac, sizeof(if0_mac)) == 0);
		CHECK(eth->ether_type == mos_htons(0x86DD));

		check_ip6_untouched(&in, &out);
	}
}

TEST(test_ip6_rewrite_decrements_hop_limit)
{
	SETUP_WORKER(PCAP);
	mlib_worker_run_once(&worker);
	CLEANUP_WORKER();

	CHECK(count_pcap_frames(PCAP_OUT) == N_PKTS);

	struct mlib_buffer in, out;
	for (uint32_t i = 0; i < N_PKTS; i++) {
		CHECK(read_pcap_frame(PCAP_IN, i, &in) == 0);
		CHECK(read_pcap_frame(PCAP_OUT, i, &out) == 0);

		const uint8_t *a = mlib_buffer_get_data(&in);
		const uint8_t *b = mlib_buffer_get_data(&out);
		CHECK(a[IP6_HLIM_OFF] == 64);
		CHECK(b[IP6_HLIM_OFF] == a[IP6_HLIM_OFF] - 1);
	}
}

TEST(test_ip6_rewrite_uses_tx_interface_mac)
{
	SETUP_CONFIG(PCAP);
	/* if1 with its own MAC; the adj leaves through if1 */
	const mnet_ether_mac_t if1_mac = {0x02, 0x00, 0x00, 0x00, 0x00, 0x03};
	/* if1 takes over PCAP_OUT; if0 writes somewhere unused */
	config.interfaces[0].backend_args =
		"rx=" PCAP_IN ",tx=" MOS_TEST_DATA_DIR "/out/pcap0_unused.pcap";
	config.interfaces[1].name = "pcap1";
	config.interfaces[1].type = MNET_INTERFACE_TYPE_PORT;
	config.interfaces[1].backend = "pcap";
	config.interfaces[1].backend_args = "tx=" PCAP_OUT;
	config.interfaces[1].ifindex = 1;
	config.interfaces[1].mtu = 1500;
	memcpy(config.interfaces[1].mac, if1_mac, sizeof(if1_mac));
	config.n_interfaces = 2;
	adjs[0].tx_if = 1;
	START_WORKER();
	CHECK(worker_res == 0);

	mlib_worker_run_once(&worker);
	CLEANUP_WORKER();

	struct mlib_buffer out;
	for (uint32_t i = 0; i < N_PKTS; i++) {
		CHECK(read_pcap_frame(PCAP_OUT, i, &out) == 0);
		struct mnet_ethernet_header *eth = mlib_buffer_get_data(&out);
		CHECK(memcmp(eth->sa, if1_mac, sizeof(if1_mac)) == 0);
	}
}

/*
 * Three pcap ports: pcap0 and pcap1 each receive their own capture, the route sends
 * everything out pcap2 (tx only). Last in the file, so its graph is the one left in
 * tests/data/out/mos_graph.dot.
 */
#define MULTI_OUT(n) MOS_TEST_DATA_DIR "/out/multi_pcap" #n ".pcap"

TEST(test_ip6_rewrite_multi_port)
{
	SETUP_CONFIG(PCAP);
	const mnet_ether_mac_t pcap1_mac = {0x02, 0x00, 0x00, 0x00, 0x00, 0x03};
	const mnet_ether_mac_t pcap2_mac = {0x02, 0x00, 0x00, 0x00, 0x00, 0x04};

	/* pcap0: ipv6_basic.pcap (4 pkts) */
	config.interfaces[0].backend_args = "rx=" PCAP_IN ",tx=" MULTI_OUT(0);

	/* pcap1: ipv6_port1.pcap (8 pkts, addressed to pcap1_mac) */
	config.interfaces[1] = config.interfaces[0];
	config.interfaces[1].name = "pcap1";
	config.interfaces[1].ifindex = 1;
	config.interfaces[1].backend_args =
		"rx=" MOS_TEST_DATA_DIR "/ipv6_port1.pcap,tx=" MULTI_OUT(1);
	memcpy(config.interfaces[1].mac, pcap1_mac, sizeof(pcap1_mac));

	/* pcap2: tx only */
	config.interfaces[2] = config.interfaces[0];
	config.interfaces[2].name = "pcap2";
	config.interfaces[2].ifindex = 2;
	config.interfaces[2].backend_args = "tx=" MULTI_OUT(2);
	memcpy(config.interfaces[2].mac, pcap2_mac, sizeof(pcap2_mac));

	config.n_interfaces = 3;
	adjs[0].tx_if = 2;
	START_WORKER();
	CHECK(worker_res == 0);

	struct mlib_rte *rx0 = find_rte_by_name(&worker, "interface-rx@pcap0");
	struct mlib_rte *rx1 = find_rte_by_name(&worker, "interface-rx@pcap1");
	struct mlib_rte *tx0 = find_rte_by_name(&worker, "interface-tx@pcap0");
	struct mlib_rte *tx2 = find_rte_by_name(&worker, "interface-tx@pcap2");
	CHECK(rx0 && rx1 && tx0 && tx2);
	/* tx-only port: no rx instance */
	CHECK(find_rte_by_name(&worker, "interface-rx@pcap2") == NULL);

	mlib_worker_run_once(&worker);

	CHECK(rx0->counter_packets == 4);
	CHECK(rx1->counter_packets == 8);
	CHECK(tx2->counter_packets == 12);
	CHECK(tx0->counter_packets == 0);
	CHECK(pool.n_free == MLIB_POOL_N);

	CLEANUP_WORKER();

	CHECK(count_pcap_frames(MULTI_OUT(0)) == 0);
	CHECK(count_pcap_frames(MULTI_OUT(1)) == 0);
	CHECK(count_pcap_frames(MULTI_OUT(2)) == 12);

	struct mlib_buffer out;
	for (uint32_t i = 0; i < 12; i++) {
		CHECK(read_pcap_frame(MULTI_OUT(2), i, &out) == 0);
		struct mnet_ethernet_header *eth = mlib_buffer_get_data(&out);
		CHECK(memcmp(eth->sa, pcap2_mac, sizeof(pcap2_mac)) == 0);
	}
}

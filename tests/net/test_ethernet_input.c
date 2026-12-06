/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/mlib/core/buffer_pool.h"
#include "mos/mlib/graph/worker.h"

#include "test_common.h"
#include "test_pcap_common.h"

TEST(test_ethernet_input_drops_ip4_pkts)
{
	SETUP_WORKER("/ip4_ip6_mix.pcap");

	struct mlib_rte *rte = find_rte_by_name(&worker, "interface-rx@pcap0");
	CHECK(rte != NULL);

	struct mlib_rte *drop_rte = find_rte_by_name(&worker, "drop");
	CHECK(drop_rte != NULL);

	struct mlib_rte *tx_rte = find_rte_by_name(&worker, "interface-tx@pcap0");
	CHECK(tx_rte != NULL);

	mlib_worker_run_once(&worker);
	CHECK(rte->counter_calls == 1);
	CHECK(drop_rte->counter_calls == 1);
	CHECK(tx_rte->counter_calls == 1);

	CHECK(rte->counter_packets == 12);
	CHECK(drop_rte->counter_packets == 8);
	CHECK(tx_rte->counter_packets == 4);

	CLEANUP_WORKER();

	/* Only 4 ip6 packets should remain out of the original 12 */
	CHECK(compare_pcaps(MOS_TEST_DATA_DIR "/out/ip4_ip6_mix.pcap",
			    MOS_TEST_DATA_DIR "/control/ip4_ip6_mix.pcap") == 4);
}

TEST(test_ethernet_input_drops_packets_meant_for_others)
{
	SETUP_WORKER("/ip6_with_diff_da_mac.pcap");

	struct mlib_rte *rx_rte = find_rte_by_name(&worker, "interface-rx@pcap0");
	CHECK(rx_rte != NULL);

	struct mlib_rte *drop_rte = find_rte_by_name(&worker, "drop");
	CHECK(drop_rte != NULL);

	struct mlib_rte *tx_rte = find_rte_by_name(&worker, "interface-tx@pcap0");
	CHECK(tx_rte != NULL);

	mlib_worker_run_once(&worker);

	CHECK(drop_rte->counter_packets == 4);
	CHECK(tx_rte->counter_packets == 4);
	CHECK(rx_rte->counter_packets == 8);

	CLEANUP_WORKER();

	CHECK(compare_pcaps(MOS_TEST_DATA_DIR "/out/ip6_with_diff_da_mac.pcap",
			    MOS_TEST_DATA_DIR "/control/ip6_with_diff_da_mac.pcap") == 4);
}

TEST(test_ethernet_input_l2_cast_mix)
{
	SETUP_WORKER("/ip6_l2_cast_mix.pcap");

	struct mlib_rte *rx_rte = find_rte_by_name(&worker, "interface-rx@pcap0");
	CHECK(rx_rte != NULL);

	struct mlib_rte *drop_rte = find_rte_by_name(&worker, "drop");
	CHECK(drop_rte != NULL);

	struct mlib_rte *tx_rte = find_rte_by_name(&worker, "interface-tx@pcap0");
	CHECK(tx_rte != NULL);

	mlib_worker_run_once(&worker);

	/* per 6: unicast-to-me, all-nodes, broadcast, other, solicited-node, other */
	CHECK(rx_rte->counter_packets == 12);
	CHECK(drop_rte->counter_packets == 4);
	CHECK(tx_rte->counter_packets == 8);
	CHECK(pool.n_free == MLIB_POOL_N);

	CLEANUP_WORKER();

	CHECK(compare_pcaps(MOS_TEST_DATA_DIR "/out/ip6_l2_cast_mix.pcap",
			    MOS_TEST_DATA_DIR "/control/ip6_l2_cast_mix.pcap") == 8);
}

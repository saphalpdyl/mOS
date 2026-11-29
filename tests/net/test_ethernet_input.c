/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/lib/core/pool.h"
#include "mos/lib/graph/worker.h"

#include "test_common.h"
#include "test_pcap_common.h"

TEST(test_ethernet_input_drops_ip4_pkts)
{
	SETUP_WORKER("/ip4_ip6_mix.pcap");

	struct mlib_rte *rte = find_rte_by_name(&worker, "pcap-rx");
	CHECK(rte != NULL);

	struct mlib_rte *drop_rte = find_rte_by_name(&worker, "drop");
	CHECK(drop_rte != NULL);

	struct mlib_rte *tx_rte = find_rte_by_name(&worker, "interface-tx");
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

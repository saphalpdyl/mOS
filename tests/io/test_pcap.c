/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "mos/config.h"
#include "mos/io/pcap.h"
#include "mos/lib/core/buffer_pool.h"
#include "mos/lib/graph/worker.h"

#include "test_common.h"
#include "test_pcap_common.h"

TEST(test_empty)
{
	SETUP_WORKER("/empty.pcap");

	mlib_worker_run_once(&worker);
	CHECK(pool.n_free == MLIB_POOL_N);

	CLEANUP_WORKER();

	CHECK(compare_pcaps(MOS_TEST_DATA_DIR "/empty.pcap", MOS_TEST_DATA_DIR "/out/empty.pcap") ==
	      0);
}

TEST(test_pcap_ip6_basic)
{
	SETUP_WORKER("/ipv6_basic.pcap");

	struct mlib_rte *rte = find_rte_by_name(&worker, "pcap-rx");
	CHECK(rte != NULL);

	mlib_worker_run_once(&worker);

	CHECK(rte->counter_calls > 0);
	CHECK(rte->counter_packets == 4);

	struct mlib_rte *tx_rte = find_rte_by_name(&worker, "interface-tx");
	CHECK(tx_rte != NULL);
	CHECK(tx_rte->counter_packets == 4);
	CHECK(tx_rte->counter_calls == 1);
	CHECK(pool.n_free == MLIB_POOL_N);

	CLEANUP_WORKER();

	CHECK(compare_pcaps(MOS_TEST_DATA_DIR "/ipv6_basic.pcap",
			    MOS_TEST_DATA_DIR "/out/ipv6_basic.pcap") == 4);
}

TEST(test_pcap_ip6_300_packets)
{
	SETUP_WORKER("/ipv6_300.pcap");

	struct mlib_rte *rte = find_rte_by_name(&worker, "pcap-rx");
	CHECK(rte != NULL);

	struct mlib_rte *tx_rte = find_rte_by_name(&worker, "interface-tx");
	CHECK(tx_rte != NULL);

	mlib_worker_run_once(&worker);
	CHECK(rte->counter_packets == MLIB_FRAME_MAX_SIZE);
	CHECK(tx_rte->counter_packets == MLIB_FRAME_MAX_SIZE);

	mlib_worker_run_once(&worker);
	CHECK(rte->counter_packets == 300);
	CHECK(tx_rte->counter_packets == 300);

	/* No more packets to process */
	mlib_worker_run_once(&worker);
	CHECK(rte->counter_packets == 300);
	CHECK(tx_rte->counter_packets == 300);
	CHECK(pool.n_free == MLIB_POOL_N);

	CLEANUP_WORKER();

	CHECK(compare_pcaps(MOS_TEST_DATA_DIR "/ipv6_300.pcap",
			    MOS_TEST_DATA_DIR "/out/ipv6_300.pcap") == 300);
}

TEST(test_pcap_oversize)
{
	SETUP_WORKER("/oversize.pcap");

	struct mlib_rte *rte = find_rte_by_name(&worker, "pcap-rx");
	CHECK(rte != NULL);

	mlib_worker_run_once(&worker);
	CHECK(rte->counter_packets == 2);
	CHECK(rte->counter_calls == 1);

	struct mlib_rte *tx_rte = find_rte_by_name(&worker, "interface-tx");
	CHECK(tx_rte != NULL);
	CHECK(tx_rte->counter_packets == 2);
	CHECK(pool.n_free == MLIB_POOL_N);

	CLEANUP_WORKER();

	CHECK(compare_pcaps(MOS_TEST_DATA_DIR "/oversize.pcap",
			    MOS_TEST_DATA_DIR "/out/oversize.pcap") == 2);
}

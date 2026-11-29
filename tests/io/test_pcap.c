/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/config.h"
#include "mos/lib/core/pool.h"
#include "mos/lib/graph/worker.h"

#include "test_common.h"

#define SETUP_WORKER(pcap_data)                                      \
	struct mos_config config;                                    \
	struct mlib_pool pool;                                       \
	struct mlib_worker worker;                                   \
	config.pcap_rx.pcap_file_path = MOS_TEST_DATA_DIR pcap_data; \
	CHECK(MOS_TEST_DATA_DIR != NULL);                            \
	mlib_pool_init(&pool, MLIB_POOL_N);                          \
	mlib_worker_init(&worker, &pool, &config)

#define CLEANUP_WORKER()           \
	mlib_worker_free(&worker); \
	mlib_pool_destroy(&pool)

TEST(test_empty)
{
	SETUP_WORKER("/empty.pcap");

	CLEANUP_WORKER();
}

TEST(test_pcap_ip6_basic)
{
	SETUP_WORKER("/ipv6_basic.pcap");

	struct mlib_rte *rte = find_rte_by_name(&worker, "pcap-rx");
	CHECK(rte != NULL);

	mlib_worker_run_once(&worker);

	CHECK(rte->counter_calls > 0);
	CHECK(rte->counter_packets == 4);

	CLEANUP_WORKER();
}

TEST(test_pcap_ip6_300_packets)
{
	SETUP_WORKER("/ipv6_300.pcap");

	struct mlib_rte *rte = find_rte_by_name(&worker, "pcap-rx");
	CHECK(rte != NULL);

	mlib_worker_run_once(&worker);
	CHECK(rte->counter_packets == MLIB_FRAME_MAX_SIZE);

	mlib_worker_run_once(&worker);
	CHECK(rte->counter_packets == 300);

	/* No more packets to process */
	mlib_worker_run_once(&worker);
	CHECK(rte->counter_packets == 300);

	CLEANUP_WORKER();
}

TEST(test_pcap_oversize)
{
	SETUP_WORKER("/oversize.pcap");

	struct mlib_rte *rte = find_rte_by_name(&worker, "pcap-rx");
	CHECK(rte != NULL);

	mlib_worker_run_once(&worker);
	CHECK(rte->counter_packets == 2);
	CHECK(rte->counter_calls == 1);

	CLEANUP_WORKER();
}

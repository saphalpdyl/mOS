/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_TEST_PCAP_COMMON_H
#define MOS_TEST_PCAP_COMMON_H

#include <stdint.h>

#include "mos/config.h"
#include "mos/lib/core/pool.h"
#include "mos/lib/graph/worker.h"

#define SETUP_WORKER(pcap_data)                                             \
	struct mos_config config = {0};                                     \
	struct mlib_pool pool;                                              \
	struct mlib_worker worker;                                          \
	config.pcap_rx.pcap_file_path = MOS_TEST_DATA_DIR pcap_data;        \
	config.pcap_tx.pcap_file_path = MOS_TEST_DATA_DIR "/out" pcap_data; \
	CHECK(MOS_TEST_DATA_DIR != NULL);                                   \
	mlib_pool_init(&pool, MLIB_POOL_N);                                 \
	mlib_worker_init(&worker, &pool, &config)

#define CLEANUP_WORKER()           \
	mlib_worker_free(&worker); \
	mlib_pool_destroy(&pool)

uint32_t compare_pcaps(const char *in_path, const char *out_path);

#endif /* MOS_TEST_PCAP_COMMON_H */

/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "mos/config.h"
#include "mos/io/pcap.h"
#include "mos/lib/core/pool.h"
#include "mos/lib/graph/worker.h"

#include "test_common.h"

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

static int read_next_packet(FILE *fptr, struct mlib_buffer *buf)
{
	struct mio_pcap_pkt_record rec;

	int res = mio_pcap_read_record(fptr, buf, &rec);
	while (res == -EMSGSIZE) {
		res = mio_pcap_read_record(fptr, buf, &rec);
	}

	return res;
}

static uint32_t compare_pcaps(const char *in_path, const char *out_path)
{
	FILE *in = fopen(in_path, "rb");
	CHECK(in != NULL);
	if (!in)
		return 0;

	FILE *out = fopen(out_path, "rb");
	CHECK(out != NULL);
	if (!out) {
		fclose(in);
		return 0;
	}

	struct mio_pcap_header in_hdr;
	struct mio_pcap_header out_hdr;
	CHECK(mio_pcap_parse_header(in, &in_hdr) == 0);
	CHECK(mio_pcap_parse_header(out, &out_hdr) == 0);

	struct mlib_buffer in_buf;
	struct mlib_buffer out_buf;
	uint32_t n_same = 0;

	while (1) {
		int in_res = read_next_packet(in, &in_buf);
		int out_res = read_next_packet(out, &out_buf);

		if (in_res != 0 || out_res != 0) {
			CHECK(in_res == -ENODATA);
			CHECK(out_res == -ENODATA);
			break;
		}

		CHECK(in_buf.data_len == out_buf.data_len);
		if (in_buf.data_len != out_buf.data_len)
			break;

		CHECK(memcmp(mlib_buffer_get_data(&in_buf), mlib_buffer_get_data(&out_buf),
			     in_buf.data_len) == 0);
		n_same++;
	}

	fclose(in);
	fclose(out);

	return n_same;
}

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

	struct mlib_rte *tx_rte = find_rte_by_name(&worker, "pcap-tx");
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

	struct mlib_rte *tx_rte = find_rte_by_name(&worker, "pcap-tx");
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

	struct mlib_rte *tx_rte = find_rte_by_name(&worker, "pcap-tx");
	CHECK(tx_rte != NULL);
	CHECK(tx_rte->counter_packets == 2);
	CHECK(pool.n_free == MLIB_POOL_N);

	CLEANUP_WORKER();

	CHECK(compare_pcaps(MOS_TEST_DATA_DIR "/oversize.pcap",
			    MOS_TEST_DATA_DIR "/out/oversize.pcap") == 2);
}

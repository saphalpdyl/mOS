/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include <string.h>

#include "mos/mlib/core/buffer_pool.h"
#include "mos/mlib/graph/worker.h"
#include "mos/mnet/interface.h"

#include "test_common.h"
#include "test_pcap_common.h"

extern const struct mnet_interface_backend __start_mnet_interface_backends[];
extern const struct mnet_interface_backend __stop_mnet_interface_backends[];

#define IN(f)  MOS_TEST_DATA_DIR "/" f
#define OUT(f) MOS_TEST_DATA_DIR "/out/" f

static const struct mnet_interface_backend *pcap_backend(void)
{
	for (const struct mnet_interface_backend *b = __start_mnet_interface_backends;
	     b < __stop_mnet_interface_backends; b++) {
		if (strcmp(b->name, "pcap") == 0)
			return b;
	}
	return NULL;
}

/* Port and key outside the interface table: one worker, this pool */
static int open_pcap(const struct mnet_interface_backend *b, const char *args,
		     struct mlib_pool *pool, void **port, void **key)
{
	if (b->global_open(NULL, args, port) != 0)
		return -1;

	struct mnet_interface iface = { .port = *port };
	struct mlib_worker worker = { .pool = pool };
	if (b->init_key_for_worker(&iface, key, 0, 1, &worker) != 0) {
		b->global_close(port);
		return -1;
	}
	return 0;
}

static void close_pcap(const struct mnet_interface_backend *b, void *port, void *key)
{
	b->port_close_rx(port, key);
	b->global_close(&port);
}

/* rx everything, tx it back out; returns the packet count */
static uint32_t copy_pcap(const char *args, struct mlib_pool *pool)
{
	const struct mnet_interface_backend *b = pcap_backend();
	void *port = NULL, *key = NULL;
	if (!b || open_pcap(b, args, pool, &port, &key) != 0)
		return UINT32_MAX;

	uint32_t bufs[MLIB_FRAME_MAX_SIZE], total = 0, n;
	while ((n = b->rx(port, key, bufs, MLIB_FRAME_MAX_SIZE)) > 0) {
		CHECK(b->tx(port, key, bufs, n) == n);
		total += n;
	}

	close_pcap(b, port, key);
	return total;
}

#define COPY_TEST(name, file, n_expected)                                                 \
	TEST(name)                                                                        \
	{                                                                                 \
		struct mlib_pool pool;                                                    \
		mlib_pool_init(&pool, MLIB_POOL_N);                                       \
		CHECK(copy_pcap("rx=" IN(file) ",tx=" OUT(file), &pool) == (n_expected)); \
		CHECK(pool.n_free == MLIB_POOL_N);                                        \
		mlib_pool_destroy(&pool);                                                 \
		CHECK(compare_pcaps(IN(file), OUT(file)) == (n_expected));                \
	}

COPY_TEST(test_empty, "empty.pcap", 0)
COPY_TEST(test_pcap_ip6_basic, "ipv6_basic.pcap", 4)
COPY_TEST(test_pcap_ip6_300_packets, "ipv6_300.pcap", 300)
/* The 3000-byte packet doesn't fit a buffer and is skipped */
COPY_TEST(test_pcap_oversize, "oversize.pcap", 2)

TEST(test_pcap_rx_bursts)
{
	struct mlib_pool pool;
	mlib_pool_init(&pool, MLIB_POOL_N);

	const struct mnet_interface_backend *b = pcap_backend();
	void *port = NULL, *key = NULL;
	CHECK(b && open_pcap(b, "rx=" IN("ipv6_300.pcap"), &pool, &port, &key) == 0);

	uint32_t bufs[MLIB_FRAME_MAX_SIZE];
	CHECK(b->rx(port, key, bufs, MLIB_FRAME_MAX_SIZE) == MLIB_FRAME_MAX_SIZE);
	mlib_pool_free_batch(&pool, bufs, MLIB_FRAME_MAX_SIZE);
	CHECK(b->rx(port, key, bufs, MLIB_FRAME_MAX_SIZE) == 300 - MLIB_FRAME_MAX_SIZE);
	mlib_pool_free_batch(&pool, bufs, 300 - MLIB_FRAME_MAX_SIZE);
	CHECK(b->rx(port, key, bufs, MLIB_FRAME_MAX_SIZE) == 0);

	close_pcap(b, port, key);
	CHECK(pool.n_free == MLIB_POOL_N);
	mlib_pool_destroy(&pool);
}

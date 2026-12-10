/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/mlib/core/buffer_pool.h"
#include "mos/mlib/core/log.h"
#include "mos/mnet/interface.h"

static int pcap_port_open(struct mnet_interface *iface, const char *args,
			  struct mlib_pool *pool, void **port)
{
	(void)pool;
	(void)args;
	(void)port;

	/* tx only: swallows everything, never receives */
	if (iface)
		iface->caps |= MNET_IF_CAP_TX;

	return 0;
}

static int pcap_port_close(void *port)
{
	(void)port;

	return 0;
}

/* BENCH: read and reset once a second by main */
uint64_t mos_bench_null_tx_pkts;

static uint32_t tx(void *port, struct mlib_pool *pool, const uint32_t *bufs, uint32_t n)
{
	(void)port;

	mos_bench_null_tx_pkts += n;

	/* Takes everything; a free failure is a double free, not a refusal */
	if (__mos_unlikely(mlib_pool_free_batch(pool, bufs, n) != 0))
		MLIB_LOG_ERR("null tx: failed to free some buffers");
	return n;
}

MNET_REGISTER_INTERFACE_BACKEND(null_tx) = {
	.name = "null",
	.port_open = pcap_port_open,
	.port_close = pcap_port_close,
	.tx = tx,
};
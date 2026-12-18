/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/mlib/core/buffer_pool.h"
#include "mos/mlib/core/log.h"
#include "mos/mlib/graph/worker.h"
#include "mos/mnet/interface.h"

static int null_global_open(struct mnet_interface *iface, const char *args, void **port)
{
	(void)args;
	(void)port;

	/* tx only: swallows everything, never receives */
	if (iface)
		iface->caps |= MNET_IF_CAP_TX;

	return 0;
}

/* No queues: every worker may send. The key is just the worker's pool */
static int null_init_key_for_worker(struct mnet_interface *iface, void **key, uint32_t worker_id,
				    uint32_t n_workers, struct mlib_worker *worker)
{
	(void)iface;
	(void)worker_id;
	(void)n_workers;

	*key = worker->pool;
	return 0;
}

static int null_port_open_tx(struct mnet_interface *iface, void *key, void *port)
{
	(void)iface;
	(void)key;
	(void)port;

	return 0;
}

/* The key is the worker's pool, not ours to free */
static int null_port_close_tx(void *port, void *key)
{
	(void)port;
	(void)key;

	return 0;
}

static int null_global_close(void **port)
{
	(void)port;

	return 0;
}

/* BENCH: read and reset once a second by main */
uint64_t mos_bench_null_tx_pkts;

static uint32_t tx(void *port, void *key, const uint32_t *bufs, uint32_t n)
{
	(void)port;
	struct mlib_pool *pool = key;

	mos_bench_null_tx_pkts += n;

	/* Takes everything; a free failure is a double free, not a refusal */
	if (__mos_unlikely(mlib_pool_free_batch(pool, bufs, n) != 0))
		MLIB_LOG_ERR("null tx: failed to free some buffers");
	return n;
}

MNET_REGISTER_INTERFACE_BACKEND(null_tx) = {
	.name = "null",
	.tx = tx,
	.port_open_tx = null_port_open_tx,
	.port_close_tx = null_port_close_tx,
	.init_key_for_worker = null_init_key_for_worker,
	.global_open = null_global_open,
	.global_close = null_global_close,
};

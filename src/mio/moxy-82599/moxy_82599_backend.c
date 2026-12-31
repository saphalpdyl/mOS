/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <uk/alloc.h>
#include <uk/netbuf.h>
#include <uk/netdev.h>

#include "mos/mio/argparse.h"
#include "mos/mlib/core/log.h"
#include "mos/mlib/core/probe.h"
#include "mos/mnet/ethernet/mac.h"
#include "mos/mnet/interface.h"

#include "moxy_82599.h"
#include "stdio.h"
#include "uk_moxy_82599.h"

#define MACSTR	   "%02x:%02x:%02x:%02x:%02x:%02x"
#define MAC2STR(a) (a)[0], (a)[1], (a)[2], (a)[3], (a)[4], (a)[5]

#define MOS_LOG_ERR(x, ...) fprintf(stderr, x "\n", ##__VA_ARGS__)

// data shared by the entire system
struct mos_moxy_port {
	uint32_t rx_qs[MOXY_82599_MAX_QUEUES_N];
	uint32_t tx_qs[MOXY_82599_MAX_QUEUES_N];

	uint32_t n_rx_qs;
	uint32_t n_tx_qs;

	struct moxy_82599_dev *dev;
	struct mnet_interface *iface;
};

// Per-node runtime data: stores per-worker things
struct mos_moxy_key {
	struct mlib_pool *pool;

	uint32_t rx_qs[MOXY_82599_MAX_QUEUES_N];
	uint32_t tx_qs[MOXY_82599_MAX_QUEUES_N];

	uint32_t n_rx_qs;
	uint32_t n_tx_qs;

	uint32_t rx_q_curr;
	uint32_t tx_q_curr;
};

static int port_close_rx(void *port, void *key)
{
	struct mos_moxy_port *p = port;

	// tx shutdown will handle it
	if ((p->iface->caps & MNET_IF_CAP_TX))
		return 0;

	free(key);
	return 0;
}

static int port_close_tx(void *port, void *key)
{
	(void)port;
	free(key);
	return 0;
}

/* Once, after every worker closed its key */
static int global_close(void **port)
{
	struct mos_moxy_port *p = *port;

	free(p->dev);
	free(p);
	*port = NULL;
	return 0;
}

static int args_to_u32(const char *args, const char *key, uint32_t *out_val)
{
	char *val_str = mio_arg_get(args, key);
	if (!val_str) {
		free(val_str);
		return -EINVAL;
	}

	uint32_t parsed_val = mio_str_to_u32(val_str);
	if (parsed_val == UINT32_MAX) {
		free(val_str);
		return -EINVAL;
	}
	free(val_str);

	*out_val = parsed_val;
	return 0;
}

static int alloc_refill_rx(void *argp /* struct mlib_pool */, uint32_t requested_count,
			   struct moxy_82599_rx_pkt *new_bufs)
{
	struct mlib_pool *pool = argp;

	if (requested_count > MOXY_82599_RX_BURST_MAX)
		requested_count = MOXY_82599_RX_BURST_MAX;

	uint32_t idxs[MOXY_82599_RX_BURST_MAX];
	int n_allocated = mlib_pool_alloc_batch(pool, idxs, requested_count);
	if (n_allocated < 0)
		return n_allocated;

	if ((uint32_t)n_allocated != requested_count) {
		MLIB_LOG_WARN("moxy_82599_backend: pool couldn't fulfill batch allocation request count");
	}

	for (int i = 0; i < n_allocated; i++) {
		struct mlib_buffer *buf = mlib_pool_get_buffer(pool, idxs[i]);
		new_bufs[i].data = buf->data + MLIB_BUF_HEADROOM_SIZE;
		new_bufs[i].cookie = idxs[i];
		new_bufs[i].len = 0;
	}

	return n_allocated;
}

static int tx_buffer_free(void *argp, uint32_t requested_count, void *tx_pkts_idx)
{
	struct mlib_pool *pool = argp;

	uint32_t original_requested_count = requested_count;
	if (requested_count > MOXY_82599_TX_BURST_MAX)
		requested_count = MOXY_82599_TX_BURST_MAX;

	int failures = mlib_pool_free_batch(pool, (uint32_t *)tx_pkts_idx, requested_count);

	return (int)original_requested_count - failures;
}

static int global_open(struct mnet_interface *iface, const char *args, void **port)
{
	uint32_t dev, nrxqs, ntxqs;
	if (args_to_u32(args, "dev", &dev) < 0 || args_to_u32(args, "n_rx_q", &nrxqs) < 0 ||
	    args_to_u32(args, "n_tx_q", &ntxqs) < 0) {
		MLIB_LOG_ERR("moxy_82599_backend: failed to parse either dev, n_tx_q and/or n_rx_q");
		return -EINVAL;
	}

	if (nrxqs > MOXY_82599_MAX_QUEUES_N || ntxqs > MOXY_82599_MAX_QUEUES_N) {
		MLIB_LOG_ERR("moxy_82599_backend: n_rx_q %u / n_tx_q %u over the max of %u", nrxqs, ntxqs,
			     MOXY_82599_MAX_QUEUES_N);
		return -EINVAL;
	}

	struct mos_moxy_port *p = calloc(1, sizeof(*p));
	if (!p)
		return -ENOMEM;

	p->n_rx_qs = nrxqs;
	p->n_tx_qs = ntxqs;

	/* Every queue the port has; init_key_for_worker shares these out */
	for (uint32_t i = 0; i < nrxqs; i++)
		p->rx_qs[i] = i;
	for (uint32_t i = 0; i < ntxqs; i++)
		p->tx_qs[i] = i;

	int res;
	struct moxy_82599_dev *moxy_82599_dev = malloc(sizeof(*moxy_82599_dev));
	if (!moxy_82599_dev) {
		free(p);
		return -ENOMEM;
	}

	if ((res = moxy_82599_get_pci_device(dev, moxy_82599_dev)) < 0) {
		MLIB_LOG_ERR("moxy_82599_backend: driver could not get pci device: err=%d", res);
		free(moxy_82599_dev);
		free(p);
		return -ENODEV;
	}

	p->dev = moxy_82599_dev;
	iface->caps = MNET_IF_CAP_RX_MQ | MNET_IF_CAP_RX | MNET_IF_CAP_TX;

	p->iface = iface;
	*port = p;

	return 0;
}

static int port_open_tx(struct mnet_interface *iface, void *key, void *port)
{
	if (!port)
		return -EINVAL;

	struct mos_moxy_key *k = key;
	struct mos_moxy_port *p = port;

	int res;

	for (int i = 0; i < k->n_tx_qs; i++) {
		uint32_t qid = k->tx_qs[i];
		struct moxy_82599_txq_conf conf = {
			.tx_free_buffer = tx_buffer_free,
			.tx_free_buffer_argp = k->pool,
		};

		if ((res = moxy_82599_setup_tx_queue(p->dev, qid, 4096, &conf)) < 0) {
			MLIB_LOG_ERR("moxy_82599_backend: driver could not setup tx queue: err=%d", res);
			return -EINVAL;
		}
	}

	return 0;
}

static int port_open_rx(struct mnet_interface *iface, void *key, void *port)
{
	if (!port)
		return -EINVAL;

	struct mos_moxy_key *k = key;
	struct mos_moxy_port *p = port;

	int res;

	for (int i = 0; i < k->n_rx_qs; i++) {
		uint32_t qid = k->rx_qs[i];
		/* After every batch, moxy calls this function to request a new batch of memory*/
		struct moxy_82599_rxq_conf conf = {
			.alloc_refill_rx = alloc_refill_rx,
			.alloc_refill_rx_argp = k->pool,
		};

		if ((res = moxy_82599_setup_rx_queue(p->dev, qid, 1024, &conf)) < 0) {
			MLIB_LOG_ERR("moxy_82599_backend: driver could not setup rx queue: err=%d", res);
			return -EINVAL;
		}
	}

	return 0;
}

static int global_start(struct mnet_interface *iface, void *port)
{
	struct mos_moxy_port *p = port;

	int res;
	if ((res = moxy_82599_start_rx(p->dev)) < 0) {
		MLIB_LOG_ERR("moxy_82599_backend: couldn't start rx : err=%d", res);
		return -1;
	}

	if ((res = moxy_82599_start_tx(p->dev)) < 0) {
		MLIB_LOG_ERR("moxy_82599_backend: couldn't start tx : err=%d", res);
		return -1;
	}

	return 0;
}

static uint32_t tx(void *port, void *key, const uint32_t *bufs, uint32_t n)
{
	struct mos_moxy_port *p = port;
	struct mos_moxy_key *k = key;

	if (n > MOXY_82599_TX_BURST_MAX)
		n = MOXY_82599_TX_BURST_MAX;

	uint32_t n_sent;
	struct moxy_82599_tx_pkt sent[MOXY_82599_TX_BURST_MAX];

	for (int i = 0; i < n; i++) {
		sent[i].cookie = bufs[i];
		sent[i].data = mlib_buffer_get_data(mlib_pool_get_buffer(k->pool, bufs[i]));
		sent[i].len = mlib_pool_get_buffer(k->pool, bufs[i])->data_len;
	}

	/* Just one queue */
	uint32_t qid = k->tx_qs[k->tx_q_curr];
	n_sent = moxy_82599_tx_send(p->dev, qid, sent, n);

	return n_sent;
}

static uint32_t rx(void *port, void *key, uint32_t *bufs, uint32_t max)
{
	struct mos_moxy_port *p = port;
	struct mos_moxy_key *k = key;

	if (max > MOXY_82599_RX_BURST_MAX)
		max = MOXY_82599_RX_BURST_MAX;

	uint32_t n_got = 0;
	struct moxy_82599_rx_pkt got[MOXY_82599_RX_BURST_MAX];

	for (uint32_t i = 0; i < k->n_rx_qs; i++) {
		uint32_t qid = k->rx_qs[k->rx_q_curr];
		k->rx_q_curr = (k->rx_q_curr + 1) % k->n_rx_qs;

		MLIB_PROBE_BEGIN(MLIB_PROBE_RX_FETCH_ONLY);
		int n = moxy_82599_rx_fetch(p->dev, qid, got + n_got, max - n_got);
		MLIB_PROBE_END(MLIB_PROBE_RX_FETCH_ONLY, n);
		if (n < 0) {
			MLIB_LOG_ERR("moxy_82599_backend: moxy_82599_rx_fetch on queue=%u failed: err=%d", qid,
				     n);
			continue;
		}

		n_got += n;
		if (n_got >= max)
			break;
	}

	for (uint32_t i = 0; i < n_got; i++) {
		struct mlib_buffer *buf = mlib_pool_get_buffer(k->pool, got[i].cookie);
		buf->data_off = MLIB_BUF_HEADROOM_SIZE;
		buf->data_len = got[i].len;
		bufs[i] = got[i].cookie;
	}

	return n_got;
}

static int init_key_for_worker(struct mnet_interface *iface, void **key, uint32_t worker_id,
			       uint32_t n_workers, struct mlib_worker *worker)
{
	struct mos_moxy_key *k = calloc(1, sizeof(struct mos_moxy_key));
	if (!k)
		return -ENOMEM;

	struct mos_moxy_port *p = iface->port;

	/* RX: worker w takes [w * R / W, (w + 1) * R / W); shares differ by at most one */
	uint32_t rx_first = worker_id * p->n_rx_qs / n_workers;
	uint32_t rx_end = (worker_id + 1) * p->n_rx_qs / n_workers;

	k->n_rx_qs = rx_end - rx_first;
	for (uint32_t i = 0; i < k->n_rx_qs; i++)
		k->rx_qs[i] = p->rx_qs[rx_first + i];

	/* TX: exactly one queue per worker */
	if (p->n_tx_qs < n_workers) {
		MLIB_LOG_ERR("moxy_82599_backend: %u tx queues for %u workers; need one each", p->n_tx_qs,
			     n_workers);
		free(k);
		return -EINVAL;
	}

	k->tx_qs[0] = p->tx_qs[worker_id];
	k->n_tx_qs = 1;

	k->rx_q_curr = 0;
	k->tx_q_curr = 0;
	k->pool = worker->pool;

	*key = k;
	return 0;
}

MNET_REGISTER_INTERFACE_BACKEND(moxy_82599) = {
	.name = "moxy-82599",
	.port_open_rx = port_open_rx,
	.port_open_tx = port_open_tx,
	.rx = rx,
	.tx = tx,
	.port_close_rx = port_close_rx,
	.port_close_tx = port_close_tx,
	.global_open = global_open,
	.global_start = global_start,
	.global_close = global_close,
	.init_key_for_worker = init_key_for_worker,
};

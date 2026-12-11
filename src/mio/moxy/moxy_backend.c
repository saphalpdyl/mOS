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

#include "moxy.h"
#include "stdio.h"
#include "uk_moxy.h"

#define MACSTR	   "%02x:%02x:%02x:%02x:%02x:%02x"
#define MAC2STR(a) (a)[0], (a)[1], (a)[2], (a)[3], (a)[4], (a)[5]

#define MOS_LOG_ERR(x, ...) fprintf(stderr, x "\n", ##__VA_ARGS__)

struct mos_moxy_port {
	uint32_t rx_qs[MOXY_MAX_QUEUES_N];
	uint32_t tx_qs[MOXY_MAX_QUEUES_N];

	uint32_t n_rx_qs;
	uint32_t n_tx_qs;

	uint32_t rx_q_curr;
	uint32_t tx_q_curr;

	struct mlib_pool *pool;
	struct moxy_dev *dev;
};

static int port_close(void *port)
{
	free(port);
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
			   struct moxy_rx_pkt *new_bufs)
{
	struct mlib_pool *pool = argp;

	if (requested_count > MOXY_RX_BURST_MAX)
		requested_count = MOXY_RX_BURST_MAX;

	uint32_t idxs[MOXY_RX_BURST_MAX];
	int n_allocated = mlib_pool_alloc_batch(pool, idxs, requested_count);
	if (n_allocated < 0)
		return n_allocated;

	if ((uint32_t)n_allocated != requested_count) {
		MLIB_LOG_WARN("moxy_backend: pool couldn't fulfill batch allocation request count");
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
	if (requested_count > MOXY_TX_BURST_MAX)
		requested_count = MOXY_TX_BURST_MAX;

	int failures = mlib_pool_free_batch(pool, (uint32_t *)tx_pkts_idx, requested_count);

	return (int)original_requested_count - failures;
}

static int port_open(struct mnet_interface *iface, const char *args, struct mlib_pool *pool,
		     void **port)
{
	if (!port)
		return -EINVAL;

	uint32_t dev, nrxqs, ntxqs;
	if (args_to_u32(args, "dev", &dev) < 0 || args_to_u32(args, "n_rx_q", &nrxqs) < 0 ||
	    args_to_u32(args, "n_tx_q", &ntxqs) < 0) {
		MLIB_LOG_ERR("moxy_backend: failed to parse either dev, n_tx_q and/or n_rx_q");
		return -EINVAL;
	}

	struct mos_moxy_port *p = calloc(1, sizeof(*p));
	if (!p)
		return -ENOMEM;

	p->pool = pool;
	p->n_rx_qs = nrxqs;
	p->n_tx_qs = ntxqs;
	p->rx_q_curr = 0; // Start from the first queue
	p->tx_q_curr = 0;

	int res;
	struct moxy_dev *moxy_dev = malloc(sizeof(*moxy_dev));
	if (!moxy_dev) {
		free(p);
		return -ENOMEM;
	}

	if ((res = moxy_get_pci_device(dev, moxy_dev)) < 0) {
		MLIB_LOG_ERR("moxy_backend: driver could not get pci device: err=%d", res);
		free(moxy_dev);
		free(p);
		return -ENODEV;
	}

	p->dev = moxy_dev;

	/* TODO: instead of creating the list, it will be fed in */
	for (int i = 0; i < nrxqs; i++) {
		p->rx_qs[i] = i;
		/* After every batch, moxy calls this function to request a new batch of memory*/
		struct moxy_rxq_conf conf = {
			.alloc_refill_rx = alloc_refill_rx,
			.alloc_refill_rx_argp = pool,
		};

		if ((res = moxy_setup_rx_queue(moxy_dev, i, 1024, &conf)) < 0) {
			MLIB_LOG_ERR("moxy_backend: driver could not setup rx queue: err=%d", res);
			return -EINVAL;
		}
	}

	for (int i = 0; i < ntxqs; i++) {
		p->tx_qs[i] = i;
		struct moxy_txq_conf conf = {
			.tx_free_buffer = tx_buffer_free,
			.tx_free_buffer_argp = pool,
		};

		if ((res = moxy_setup_tx_queue(moxy_dev, i, 4096, &conf)) < 0) {
			MLIB_LOG_ERR("moxy_backend: driver could not setup tx queue: err=%d", res);
			return -EINVAL;
		}
	}

	if ((res = moxy_start_rx(moxy_dev)) < 0) {
		MLIB_LOG_ERR("moxy_backend: couldn't start rx : err=%d", res);
		return -1;
	}

	if ((res = moxy_start_tx(moxy_dev)) < 0) {
		MLIB_LOG_ERR("moxy_backend: couldn't start tx : err=%d", res);
		return -1;
	}

	iface->caps = MNET_IF_CAP_RX_MQ | MNET_IF_CAP_RX | MNET_IF_CAP_TX;

	*port = p;

	return 0;
}

static uint32_t tx(void *port, struct mlib_pool *pool, const uint32_t *bufs, uint32_t n)
{
	struct mos_moxy_port *p = port;

	if (n > MOXY_TX_BURST_MAX)
		n = MOXY_TX_BURST_MAX;

	uint32_t n_sent;
	struct moxy_tx_pkt sent[MOXY_TX_BURST_MAX];

	for (int i = 0; i < n; i++) {
		sent[i].cookie = bufs[i];
		sent[i].data = mlib_buffer_get_data(mlib_pool_get_buffer(pool, bufs[i]));
		sent[i].len = mlib_pool_get_buffer(pool, bufs[i])->data_len;
	}

	/* Just one queue */
	uint32_t qid = p->tx_q_curr;
	n_sent = moxy_tx_send(p->dev, qid, sent, n);

	return n_sent;
}

static uint32_t rx(void *port, struct mlib_pool *pool, uint32_t *bufs, uint32_t max)
{
	struct mos_moxy_port *p = port;

	if (max > MOXY_RX_BURST_MAX)
		max = MOXY_RX_BURST_MAX;

	uint32_t n_got = 0;
	struct moxy_rx_pkt got[MOXY_RX_BURST_MAX];

	for (uint32_t i = 0; i < p->n_rx_qs; i++) {
		uint32_t qid = p->rx_q_curr;
		p->rx_q_curr = (p->rx_q_curr + 1) % p->n_rx_qs;

		MLIB_PROBE_BEGIN(MLIB_PROBE_RX_FETCH_ONLY);
		int n = moxy_rx_fetch(p->dev, qid, got + n_got, max - n_got);
		MLIB_PROBE_END(MLIB_PROBE_RX_FETCH_ONLY, n);
		if (n < 0) {
			MLIB_LOG_ERR("moxy_backend: moxy_rx_fetch on queue=%u failed: err=%d", qid,
				     n);
			continue;
		}

		n_got += n;
		if (n_got >= max)
			break;
	}

	for (uint32_t i = 0; i < n_got; i++) {
		struct mlib_buffer *buf = mlib_pool_get_buffer(pool, got[i].cookie);
		buf->data_off = MLIB_BUF_HEADROOM_SIZE;
		buf->data_len = got[i].len;
		bufs[i] = got[i].cookie;
	}

	return n_got;
}

MNET_REGISTER_INTERFACE_BACKEND(moxy) = {
	.name = "moxy",
	.port_close = port_close,
	.port_open = port_open,
	.rx = rx,
	.tx = tx,
};

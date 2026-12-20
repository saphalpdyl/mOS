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
#include "mos/mlib/graph/worker.h"
#include "mos/mnet/ethernet/mac.h"
#include "mos/mnet/interface.h"

#include "stdio.h"

#define MACSTR	   "%02x:%02x:%02x:%02x:%02x:%02x"
#define MAC2STR(a) (a)[0], (a)[1], (a)[2], (a)[3], (a)[4], (a)[5]

#define MOS_LOG_ERR(x, ...) fprintf(stderr, x "\n", ##__VA_ARGS__)
#define MOS_LOG_DEFINE

struct mos_uk_port {
	uint16_t rx_qid;
	uint16_t tx_qid;

	struct uk_netdev_conf dev_conf;

	struct uk_netdev *dev;
	struct uk_netdev_info info;
	struct uk_alloc *ua;

	/* Cache line boundary; cold line below*/
	__attribute__((aligned(64))) uint8_t _pad[0];

	uint32_t dev_id;

	struct uk_netdev_rxqueue_conf _debug_rxq_conf;
	struct uk_netdev_txqueue_conf _debug_txq_conf;
	const char *_debug_args;
};

/* Per-worker: its pool, and whether it owns the one rx queue */
struct mos_uk_key {
	struct mlib_pool *pool;
	uint8_t has_rx;
};

struct mos_uk_priv {
	/* index (pointer) on mlib_pool */
	uint32_t idx;
	struct mlib_pool *pool;
};

static uint16_t alloc_rxpkts(void *argp, struct uk_netbuf *pkt_buffers[], uint16_t requested_count);

/* Once, after every worker closed its key */
static int global_close(void **port)
{
	free(*port);
	*port = NULL;
	return 0;
}

/**
 * Unikraft Network API
 *
 * The Unikraft netdev API provides a generalized interface between network
 * device drivers and network stack implementations or low-level network
 * applications.
 *
 * Most API interfaces take as parameter a reference to the corresponding
 * Unikraft Network Device (struct uk_netdev) which can be initially obtained
 * by its ID by calling uk_netdev_get(). The network application should store
 * this reference and use it for subsequent API calls.
 *
 * The functions exported by the Unikraft NET API to setup a device
 * must be invoked in the following order:
 *     - uk_netdev
 *     - uk_netdev_probe()
 *     - uk_netdev_configure()
 *     - uk_netdev_txq_configure()
 *     - uk_netdev_rxq_configure()
 *     - uk_netdev_start()
 * The transmit and receive functions should not be invoked when the
 * device is not started.
 *
 * There are 4 states in which a network device can be found:
 *     - UK_NETDEV_UNPROBED
 *     - UK_NETDEV_UNCONFIGURED
 *     - UK_NETDEV_CONFIGURED
 *     - UK_NETDEV_RUNNING
 *
 * global_open: probe + configure (+ mtu, mac: both allowed once CONFIGURED)
 * port_open_tx/rx, per worker: txq/rxq configure with the worker's pool
 * global_start: uk_netdev_start
 */
static int global_open(struct mnet_interface *iface, const char *args, void **port)
{
	int err;

	if (!port)
		return -EINVAL;

	char *dev_id_str = mio_arg_get(args, "dev");
	if (!dev_id_str) {
		free(dev_id_str);
		return -EINVAL;
	}

	uint32_t dev_id = mio_str_to_u32(dev_id_str);
	if (dev_id == UINT32_MAX || dev_id >= uk_netdev_count()) {
		free(dev_id_str);
		return -EINVAL;
	}

	free(dev_id_str);

	struct mos_uk_port *p = calloc(1, sizeof(*p));
	if (!p)
		return -ENOMEM;

	void *opened = p;
	struct uk_netdev *dev = uk_netdev_get(dev_id);
	p->dev = dev;
	p->dev_id = dev_id;

	if ((err = uk_netdev_probe(dev)) < 0) {
		MOS_LOG_ERR("failed to probe dev %d: err = %d", dev_id, err);
		global_close(&opened);
		return err;
	}

	uk_netdev_info_get(dev, &p->info);

	struct uk_netdev_conf conf = {
		.lro = 0,
		.nb_rx_queues = 1,
		.nb_tx_queues = 1,
	};
	if ((err = uk_netdev_configure(dev, &conf))) {
		MOS_LOG_ERR("failed to configure dev %d: err = %d", dev_id, err);
		global_close(&opened);
		return err;
	}

	p->dev_conf = conf;
	p->_debug_args = args;
	p->ua = uk_alloc_get_default();
	p->tx_qid = 0;
	p->rx_qid = 0;

	/* Configuring stuff */
	if (iface->mtu == 0) {
		iface->mtu = uk_netdev_mtu_get(dev);
	} else if (iface->mtu != uk_netdev_mtu_get(dev)) {
		if ((err = uk_netdev_mtu_set(dev, iface->mtu)) < 0) {
			MOS_LOG_ERR("failed to set mtu %d for dev %d: err = %d", iface->mtu, dev_id,
				    err);
			global_close(&opened);
			return err;
		}
	}

	if ((err = uk_netdev_promiscuous_set(dev, 1)) != 0) {
		MOS_LOG_ERR("failed to set promiscuous mode for device %d: err=%d", dev_id, err);
	}

	/* Fetch MAC address */
	const struct uk_hwaddr *dev_hwaddr = uk_netdev_hwaddr_get(dev);
	if (!dev_hwaddr) {
		MOS_LOG_ERR("failed to get hwaddr for dev %d", dev_id);
		global_close(&opened);
		return -EIO;
	}

	/* We assume unset mac to be filled */
	if (mnet_ether_is_mac_unset(iface->mac)) {
		memcpy(iface->mac, dev_hwaddr->addr_bytes, MNET_MAC_ADDR_SIZE);
	} else if (memcmp(iface->mac, dev_hwaddr->addr_bytes, MNET_MAC_ADDR_SIZE) != 0) {
		struct uk_hwaddr hwaddr;
		memcpy(hwaddr.addr_bytes, iface->mac, MNET_MAC_ADDR_SIZE);

		if ((err = uk_netdev_hwaddr_set(dev, &hwaddr)) < 0) {
			MOS_LOG_ERR("failed to set MAC for dev %d: err = %d", dev_id, err);
			global_close(&opened);
			return err;
		}
	}

	/* Later this depends on the configuration, for now both tx and rx is support by virtio*/
	iface->caps = MNET_IF_CAP_RX | MNET_IF_CAP_TX;

	*port = p;
	return 0;
}

/* One rx and one tx queue: same share rule as moxy with a single queue each */
static int init_key_for_worker(struct mnet_interface *iface, void **key, uint32_t worker_id,
			       uint32_t n_workers, struct mlib_worker *worker)
{
	(void)iface;

	/* TX: exactly one queue per worker, and this device has one */
	if (n_workers > 1) {
		MOS_LOG_ERR("uknetdev: one tx queue can't serve %u workers", n_workers);
		return -EINVAL;
	}

	struct mos_uk_key *k = calloc(1, sizeof(*k));
	if (!k)
		return -ENOMEM;

	uint32_t rx_first = worker_id * 1 / n_workers;
	uint32_t rx_end = (worker_id + 1) * 1 / n_workers;

	k->pool = worker->pool;
	k->has_rx = rx_end > rx_first;

	*key = k;
	return 0;
}

static int port_open_tx(struct mnet_interface *iface, void *key, void *port)
{
	(void)iface;
	(void)key;

	struct mos_uk_port *p = port;
	if (!p)
		return -EINVAL;

	int err;
	struct uk_netdev_txqueue_conf txq_conf = {
		.a = p->ua,
	};

	if ((err = uk_netdev_txq_configure(p->dev, p->tx_qid, 256, &txq_conf)) < 0) {
		MOS_LOG_ERR("failed to configure tx queue with qid %d and %d descriptors for dev "
			    "%d: err = %d",
			    p->tx_qid, 256, p->dev_id, err);
		return err;
	}

	p->_debug_txq_conf = txq_conf;
	return 0;
}

static int port_open_rx(struct mnet_interface *iface, void *key, void *port)
{
	(void)iface;

	struct mos_uk_port *p = port;
	struct mos_uk_key *k = key;
	if (!p || !k)
		return -EINVAL;

	if (!k->has_rx)
		return 0;

	int err;
	struct uk_netdev_rxqueue_conf rxq_conf = {0};
	rxq_conf.a = p->ua;
	rxq_conf.callback = NULL; /* PMD, no interrupts needed */
	rxq_conf.callback_cookie = NULL;

	/* Refills come from this worker's pool */
	rxq_conf.alloc_rxpkts = alloc_rxpkts;
	rxq_conf.alloc_rxpkts_argp = k;

	if ((err = uk_netdev_rxq_configure(p->dev, p->rx_qid, 256, &rxq_conf)) < 0) {
		MOS_LOG_ERR("failed to configure rx queue with qid %d and %d descriptors for dev "
			    "%d: err = %d",
			    p->rx_qid, 256, p->dev_id, err);
		return err;
	}

	p->_debug_rxq_conf = rxq_conf;
	return 0;
}

static int global_start(struct mnet_interface *iface, void *port)
{
	(void)iface;

	struct mos_uk_port *p = port;
	int err;
	if ((err = uk_netdev_start(p->dev)) < 0) {
		MOS_LOG_ERR("failed to start dev %d: err = %d", p->dev_id, err);
		return err;
	}

	return 0;
}

static int port_close_rx(void *port, void *key)
{
	(void)port;

	// tx shutdown will handle it: the port is always tx capable
	(void)key;
	return 0;
}

static int port_close_tx(void *port, void *key)
{
	(void)port;
	free(key);
	return 0;
}

static uint16_t alloc_rxpkts(void *argp, struct uk_netbuf *pkt_buffers[], uint16_t requested_count)
{
	struct mos_uk_key *key = argp;

	if (!key || !key->pool) {
		MOS_LOG_ERR("device configured incorrectly");
		return 0;
	}

	uint16_t allocated = 0;

	uint32_t idx_bufs[MLIB_FRAME_MAX_SIZE];
	int n_allocated = mlib_pool_alloc_batch(key->pool, idx_bufs, requested_count);
	if (n_allocated < 0)
		n_allocated = 0;

	if (n_allocated < requested_count) {
		MOS_LOG_ERR("pool saturated, could not allocate requested count of buffers: "
			    "requested %d | allocated %d",
			    requested_count, n_allocated);
	}

	int can_request_count = requested_count - (requested_count - n_allocated);

	for (int i = 0; i < can_request_count; i++) {
		struct mlib_buffer *buf = mlib_pool_get_buffer(key->pool, idx_bufs[i]);

		struct uk_netbuf *ukbuf =
			uk_netbuf_prepare_buf(buf->data, sizeof(buf->data), MLIB_BUF_HEADROOM_SIZE,
					      sizeof(struct mos_uk_priv), 0);

		if (!ukbuf) {
			MOS_LOG_ERR("alloc_rxpkts could not allocate buffer");
			mlib_pool_free(key->pool, idx_bufs[i]);
			continue;
		}

		struct mos_uk_priv *priv = ukbuf->priv;
		priv->idx = idx_bufs[i];
		priv->pool = key->pool;

		ukbuf->len = ukbuf->buflen - MLIB_BUF_HEADROOM_SIZE;

		pkt_buffers[allocated] = ukbuf;
		allocated++;
	}

	return allocated;
}

static void tx_dtor(struct uk_netbuf *ukbuf)
{
	struct mos_uk_priv *priv = ukbuf->priv;
	mlib_pool_free(priv->pool, priv->idx);
}

static uint32_t tx(void *port, void *key, const uint32_t *bufs, uint32_t n)
{
	struct mos_uk_port *p = port;
	struct mos_uk_key *k = key;
	if (!port) {
		MOS_LOG_ERR("port is NULL during tx");
		return 0;
	}

	uint32_t n_sent = 0;
	while (n_sent < n) {
		struct mlib_buffer *buf = mlib_pool_get_buffer(k->pool, bufs[n_sent]);
		struct uk_netbuf *ukbuf =
			uk_netbuf_alloc_indir(p->ua, buf->data, sizeof(buf->data), buf->data_off,
					      sizeof(struct mos_uk_priv), tx_dtor);
		if (!ukbuf) {
			MOS_LOG_ERR("tx could not prepare buffer");
			return n_sent;
		}

		struct mos_uk_priv *priv = ukbuf->priv;
		priv->idx = bufs[n_sent];
		priv->pool = k->pool;
		ukbuf->len = buf->data_len;

		int r = uk_netdev_tx_one(p->dev, p->tx_qid, ukbuf);
		if (r < 0) {
			MOS_LOG_ERR("tx_one could not send a pkt: err = %d", r);
			ukbuf->dtor = NULL;
			uk_netbuf_free(ukbuf);
			return n_sent;
		}

		if (r & UK_NETDEV_STATUS_SUCCESS) {
			n_sent++;
			if (r & UK_NETDEV_STATUS_MORE)
				continue;

			break;
		}

		MOS_LOG_ERR("the loop shouldn't reach here");
		ukbuf->dtor = NULL;
		uk_netbuf_free(ukbuf);
		return n_sent;
	}

	return n_sent;
}

static uint32_t rx(void *port, void *key, uint32_t *bufs, uint32_t max)
{
	struct mos_uk_port *p = port;
	struct mos_uk_key *k = key;
	if (!port) {
		MOS_LOG_ERR("port is NULL during rx");
		return 0;
	}

	if (!k->has_rx)
		return 0;

	uint32_t n_got = 0;
	while (1) {
		struct uk_netbuf *nb;
		int r = uk_netdev_rx_one(p->dev, p->rx_qid, &nb);
		if (r < 0) {
			MOS_LOG_ERR("rx_one could not fetch a packet: err = %d", r);
			return n_got;
		}

		if (r & UK_NETDEV_STATUS_UNDERRUN)
			MOS_LOG_ERR("rx_one could not refill the ring");

		if (!(r & UK_NETDEV_STATUS_SUCCESS))
			return n_got;

		uint32_t idx = ((struct mos_uk_priv *)nb->priv)->idx;
		struct mlib_buffer *buf = mlib_pool_get_buffer(k->pool, idx);
		buf->data_off = (uint32_t)((uint8_t *)nb->data - buf->data);
		buf->data_len = nb->len;

		bufs[n_got] = idx;
		n_got++;

		if (r & UK_NETDEV_STATUS_MORE && n_got < max) {
			// We have more packets
			continue;
		}

		return n_got;
	}
}

MNET_REGISTER_INTERFACE_BACKEND(uknetdev) = {
	.name = "uknetdev",
	.rx = rx,
	.tx = tx,
	.port_open_rx = port_open_rx,
	.port_open_tx = port_open_tx,
	.port_close_rx = port_close_rx,
	.port_close_tx = port_close_tx,
	.init_key_for_worker = init_key_for_worker,
	.global_open = global_open,
	.global_start = global_start,
	.global_close = global_close,
};

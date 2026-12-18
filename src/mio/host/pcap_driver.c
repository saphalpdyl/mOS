/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mos/mio/argparse.h"
#include "mos/mio/pcap.h"
#include "mos/mlib/core/buffer_pool.h"
#include "mos/mlib/core/log.h"
#include "mos/mlib/graph/worker.h"
#include "mos/mnet/interface.h"

struct pcap_port {
	FILE *tx;
	FILE *rx;
};

static int open_tx(struct pcap_port *p, const char *path)
{
	p->tx = fopen(path, "wb+");
	if (!p->tx) {
		MLIB_LOG_ERR("can't open %s: %s", path, strerror(errno));
		return -EIO;
	}

	const struct mio_pcap_header hdr = {
		.magic_number = 0xA1B23C4D,
		.major_version = 4,
		.minor_version = 2,
		.is_timestamp_microsecond = 0,
	};

	if (mio_pcap_write_header(p->tx, &hdr) != 0) {
		MLIB_LOG_ERR("failed to write the pcap header to %s: %s", path, strerror(errno));
		return -EIO;
	}

	return 0;
}

static int open_rx(struct pcap_port *p, const char *path)
{
	p->rx = fopen(path, "rb");
	if (!p->rx) {
		MLIB_LOG_ERR("can't open %s: %s", path, strerror(errno));
		return -EIO;
	}

	struct mio_pcap_header hdr;
	if (mio_pcap_parse_header(p->rx, &hdr) != 0) {
		MLIB_LOG_ERR("%s: not a pcap file", path);
		return -EINVAL;
	}

	return 0;
}

/* Shared by every worker; the files are opened once */
static int pcap_global_close(void **port)
{
	struct pcap_port *p = *port;
	int res = 0;

	if (p->tx && fclose(p->tx) != 0) {
		MLIB_LOG_ERR("pcap tx file could not be closed: %s", strerror(errno));
		res = -EIO;
	}
	if (p->rx && fclose(p->rx) != 0) {
		MLIB_LOG_ERR("pcap rx file could not be closed: %s", strerror(errno));
		res = -EIO;
	}

	free(p);
	*port = NULL;
	return res;
}

/* args: "rx=<path>,tx=<path>"; either may be left out, not both */
static int pcap_global_open(struct mnet_interface *iface, const char *args, void **port)
{
	char *rx_path = mio_arg_get(args, "rx");
	char *tx_path = mio_arg_get(args, "tx");
	if (!rx_path && !tx_path) {
		MLIB_LOG_ERR("pcap backend needs args \"rx=<path>\" and/or \"tx=<path>\"");
		return -EINVAL;
	}

	int res = 0;
	struct pcap_port *p = calloc(1, sizeof(*p));
	if (!p)
		res = -ENOMEM;
	if (res == 0 && tx_path)
		res = open_tx(p, tx_path);
	if (res == 0 && rx_path)
		res = open_rx(p, rx_path);

	free(rx_path);
	free(tx_path);

	if (res != 0) {
		if (p) {
			void *opened = p;
			pcap_global_close(&opened);
		}
		return res;
	}

	/* NULL iface: opened outside the interface table (io_tests) */
	if (iface) {
		iface->caps |= p->rx ? MNET_IF_CAP_RX : 0;
		iface->caps |= p->tx ? MNET_IF_CAP_TX : 0;
	}

	*port = p;
	return 0;
}

/* Per-worker: its pool, and whether it reads the file */
struct pcap_key {
	struct mlib_pool *pool;
	uint8_t has_rx;
};

/* One file is one queue: same share rule as moxy with a single rx queue */
static int pcap_init_key_for_worker(struct mnet_interface *iface, void **key, uint32_t worker_id,
				    uint32_t n_workers, struct mlib_worker *worker)
{
	struct pcap_port *p = iface->port;

	/* TX: exactly one queue per worker, and a file is one queue */
	if (p->tx && n_workers > 1) {
		MLIB_LOG_ERR("pcap: one tx file can't serve %u workers", n_workers);
		return -EINVAL;
	}

	struct pcap_key *k = calloc(1, sizeof(*k));
	if (!k)
		return -ENOMEM;

	uint32_t rx_first = worker_id * 1 / n_workers;
	uint32_t rx_end = (worker_id + 1) * 1 / n_workers;

	k->pool = worker->pool;
	k->has_rx = p->rx && rx_end > rx_first;

	*key = k;
	return 0;
}

/* Files are already open; nothing per worker */
static int pcap_port_open_rx(struct mnet_interface *iface, void *key, void *port)
{
	(void)iface;
	(void)key;
	(void)port;

	return 0;
}

static int pcap_port_open_tx(struct mnet_interface *iface, void *key, void *port)
{
	(void)iface;
	(void)key;
	(void)port;

	return 0;
}

/* rx and tx nodes each get their own key */
static int pcap_port_close_rx(void *port, void *key)
{
	(void)port;
	free(key);
	return 0;
}

static int pcap_port_close_tx(void *port, void *key)
{
	(void)port;
	free(key);
	return 0;
}

/*
 * Reads up to max packets into fresh buffers; returns how many. 0 at end of file.
 * The caller sets rx_if: the port doesn't know its interface.
 */
static uint32_t pcap_rx(void *port, void *key, uint32_t *out_bufs, uint32_t max)
{
	struct pcap_port *p = port;
	struct pcap_key *k = key;
	if (!p->rx || !k->has_rx)
		return 0;

	uint32_t n = 0;
	while (n < max) {
		int idx = mlib_pool_alloc(k->pool);
		if (idx < 0)
			break;

		struct mio_pcap_pkt_record rec;
		struct mlib_buffer *buf = mlib_pool_get_buffer(k->pool, (uint32_t)idx);
		int res = mio_pcap_read_record(p->rx, buf, &rec);
		if (__mos_unlikely(res != 0)) {
			mlib_pool_free(k->pool, (uint32_t)idx);
			/* Too big for a buffer: skip it; anything else (end of file) stops */
			if (res == -EMSGSIZE)
				continue;
			break;
		}

		out_bufs[n++] = (uint32_t)idx;
	}

	return n;
}

/* Takes every buffer; a failed write only loses that record */
static uint32_t pcap_tx(void *port, void *key, const uint32_t *bufs, uint32_t n)
{
	struct pcap_port *p = port;
	struct pcap_key *k = key;

	for (uint32_t i = 0; i < n; i++) {
		const struct mlib_buffer *buf = mlib_pool_get_buffer(k->pool, bufs[i]);
		if (mio_pcap_write_record(p->tx, buf) != 0)
			MLIB_LOG_WARN("failed to write a pcap record");
	}

	mlib_pool_free_batch(k->pool, bufs, n);

	return n;
}

MNET_REGISTER_INTERFACE_BACKEND(pcap) = {
	.name = "pcap",
	.tx = pcap_tx,
	.rx = pcap_rx,
	.port_open_rx = pcap_port_open_rx,
	.port_open_tx = pcap_port_open_tx,
	.port_close_rx = pcap_port_close_rx,
	.port_close_tx = pcap_port_close_tx,
	.init_key_for_worker = pcap_init_key_for_worker,
	.global_open = pcap_global_open,
	.global_close = pcap_global_close,
};

/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mos/io/pcap.h"
#include "mos/lib/core/buffer_pool.h"
#include "mos/lib/core/log.h"
#include "mos/net/interface.h"

struct pcap_port {
	FILE *tx;
	FILE *rx;
};

/* Copies the value of `key` from "k1=v1,k2=v2" into a malloc'd string; NULL if absent */
static char *arg_dup(const char *args, const char *key)
{
	size_t key_len = strlen(key);

	for (const char *p = args; p && *p;) {
		const char *end = strchr(p, ',');
		size_t len = end ? (size_t)(end - p) : strlen(p);

		if (len > key_len && strncmp(p, key, key_len) == 0 && p[key_len] == '=') {
			size_t val_len = len - key_len - 1;
			char *val = malloc(val_len + 1);
			if (!val)
				return NULL;
			memcpy(val, p + key_len + 1, val_len);
			val[val_len] = '\0';
			return val;
		}

		p = end ? end + 1 : NULL;
	}

	return NULL;
}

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

static int pcap_port_close(void *port)
{
	struct pcap_port *p = port;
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
	return res;
}

/* args: "rx=<path>,tx=<path>"; either may be left out, not both */
static int pcap_port_open(struct mnet_interface *iface, const char *args, void **port)
{

	char *rx_path = arg_dup(args, "rx");
	char *tx_path = arg_dup(args, "tx");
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
		if (p)
			pcap_port_close(p);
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

/*
 * Reads up to max packets into fresh buffers; returns how many. 0 at end of file.
 * The caller sets rx_if: the port doesn't know its interface.
 */
static uint32_t pcap_rx(void *port, struct mlib_pool *pool, uint32_t *bufs, uint32_t max)
{
	struct pcap_port *p = port;
	if (!p->rx)
		return 0;

	uint32_t n = 0;
	while (n < max) {
		int idx = mlib_pool_alloc(pool);
		if (idx < 0)
			break;

		struct mio_pcap_pkt_record rec;
		struct mlib_buffer *buf = mlib_pool_get_buffer(pool, (uint32_t)idx);
		int res = mio_pcap_read_record(p->rx, buf, &rec);
		if (__mos_unlikely(res != 0)) {
			mlib_pool_free(pool, (uint32_t)idx);
			/* Too big for a buffer: skip it; anything else (end of file) stops */
			if (res == -EMSGSIZE)
				continue;
			break;
		}

		bufs[n++] = (uint32_t)idx;
	}

	return n;
}

/* Takes every buffer; a failed write only loses that record */
static uint32_t pcap_tx(void *port, struct mlib_pool *pool, const uint32_t *bufs, uint32_t n)
{
	struct pcap_port *p = port;

	for (uint32_t i = 0; i < n; i++) {
		const struct mlib_buffer *buf = mlib_pool_get_buffer(pool, bufs[i]);
		if (mio_pcap_write_record(p->tx, buf) != 0)
			MLIB_LOG_WARN("failed to write a pcap record");
	}

	mlib_pool_free_batch(pool, bufs, n);

	return n;
}

MNET_REGISTER_INTERFACE_BACKEND(pcap) = {
	.name = "pcap",
	.tx = pcap_tx,
	.rx = pcap_rx,
	.port_open = pcap_port_open,
	.port_close = pcap_port_close,
};

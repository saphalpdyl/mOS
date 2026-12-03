/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

/*
 * pcap interface backend (host only). Each port writes its tx packets to a pcap file.
 * args: "tx=<path>"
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

static int pcap_port_open(struct mnet_interface *iface, const char *args, void **port)
{
	(void)iface;

	char *tx_path = arg_dup(args, "tx");
	if (!tx_path) {
		MLIB_LOG_ERR("pcap backend needs args \"tx=<path>\"");
		return -EINVAL;
	}

	struct pcap_port *p = calloc(1, sizeof(*p));
	if (!p) {
		free(tx_path);
		return -ENOMEM;
	}

	p->tx = fopen(tx_path, "wb+");
	if (!p->tx) {
		MLIB_LOG_ERR("can't open %s: %s", tx_path, strerror(errno));
		free(tx_path);
		free(p);
		return -EIO;
	}
	free(tx_path);

	const struct mio_pcap_header hdr = {
		.magic_number = 0xA1B23C4D,
		.major_version = 4,
		.minor_version = 2,
		.is_timestamp_microsecond = 0,
	};

	if (mio_pcap_write_header(p->tx, &hdr) != 0) {
		MLIB_LOG_ERR("failed to write the pcap header: %s", strerror(errno));
		fclose(p->tx);
		free(p);
		return -EIO;
	}

	*port = p;
	return 0;
}

static int pcap_port_close(void *port)
{
	struct pcap_port *p = port;
	int res = 0;

	if (p->tx && fclose(p->tx) != 0) {
		MLIB_LOG_ERR("pcap file could not be closed: %s", strerror(errno));
		res = -EIO;
	}

	free(p);
	return res;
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
	.port_open = pcap_port_open,
	.port_close = pcap_port_close,
};

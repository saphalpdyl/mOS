/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

/*
 * Bench input node: loads every packet of config.pcap_rx into memory once, then
 * replays them forever, a full frame per poll. No file access after init.
 */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mos/config.h"
#include "mos/mio/pcap.h"
#include "mos/mlib/core/buffer_pool.h"
#include "mos/mlib/core/log.h"
#include "mos/mlib/graph/node.h"
#include "mos/mlib/graph/worker.h"

extern const uint8_t bench_pcap_start[], bench_pcap_end[];

enum { NODE_NEXT_DROP, NODE_NEXT_ETHERNET_INPUT };

struct replay_pkt {
	uint32_t len;
	uint32_t off; /* into bytes */
};

struct replay_data {
	uint8_t *bytes;
	struct replay_pkt *pkts;
	uint32_t n_pkts;
	uint32_t next; /* next packet to replay */
	uint32_t ifindex;
};

static uint32_t process_frame(struct mlib_worker *worker, mlib_rte_handle_t self,
			      mlib_frame_handle_t frame_handle)
{
	(void)frame_handle;
	struct replay_data *d = mlib_get_rte(self)->data;

	uint32_t bufs[MLIB_FRAME_MAX_SIZE];
	uint16_t nexts[MLIB_FRAME_MAX_SIZE];
	uint32_t n = (uint32_t)mlib_pool_alloc_batch(worker->pool, bufs, MLIB_FRAME_MAX_SIZE);

	for (uint32_t i = 0; i < n; i++) {
		const struct replay_pkt *p = &d->pkts[d->next];
		if (++d->next == d->n_pkts)
			d->next = 0;

		struct mlib_buffer *buf = mlib_pool_get_buffer(worker->pool, bufs[i]);
		memcpy(mlib_buffer_get_data(buf), d->bytes + p->off, p->len);
		buf->data_len = p->len;
		buf->rx_if = d->ifindex;
		nexts[i] = NODE_NEXT_ETHERNET_INPUT;
	}

	if (n)
		mlib_worker_node_send_to_nexts(worker, self, bufs, nexts, n);

	return n;
}

static void free_data(struct replay_data *d)
{
	free(d->bytes);
	free(d->pkts);
	free(d);
}

/* Appends every readable record of f to d */
static int load(FILE *f, struct replay_data *d)
{
	struct mlib_buffer *tmp = malloc(sizeof(*tmp));
	if (!tmp)
		return -ENOMEM;

	size_t bytes_cap = 0, bytes_len = 0;
	uint32_t pkts_cap = 0;
	int res = 0;

	for (;;) {
		struct mio_pcap_pkt_record rec;
		mlib_buffer_init(tmp, NULL);
		res = mio_pcap_read_record(f, tmp, &rec);
		if (res == -ENODATA) {
			res = 0;
			break;
		}
		if (res == -EMSGSIZE)
			continue; /* too big for a buffer; skip */
		if (res != 0)
			break;

		if (d->n_pkts == pkts_cap) {
			pkts_cap = pkts_cap ? pkts_cap * 2 : 64;
			void *np = realloc(d->pkts, pkts_cap * sizeof(*d->pkts));
			if (!np) {
				res = -ENOMEM;
				break;
			}
			d->pkts = np;
		}
		while (bytes_len + tmp->data_len > bytes_cap) {
			bytes_cap = bytes_cap ? bytes_cap * 2 : 16384;
			void *nb = realloc(d->bytes, bytes_cap);
			if (!nb) {
				res = -ENOMEM;
				goto out;
			}
			d->bytes = nb;
		}

		memcpy(d->bytes + bytes_len, mlib_buffer_get_data(tmp), tmp->data_len);
		d->pkts[d->n_pkts++] = (struct replay_pkt){
			.len = tmp->data_len,
			.off = (uint32_t)bytes_len,
		};
		bytes_len += tmp->data_len;
	}

out:
	free(tmp);
	return res;
}

static int init(struct mlib_worker *worker, mlib_rte_handle_t self)
{
	const struct mos_config *config = worker->config;
	if (!config)
		return -EINVAL;

	/* No path: replay the pcap embedded by pcap_embed.S */
	const char *src = config->pcap_rx.pcap_file_path ? config->pcap_rx.pcap_file_path
							 : "embedded pcap";
	FILE *f = config->pcap_rx.pcap_file_path
			  ? fopen(config->pcap_rx.pcap_file_path, "r")
			  : fmemopen((void *)bench_pcap_start,
				     (size_t)(bench_pcap_end - bench_pcap_start), "r");

	if (!f) {
		MLIB_LOG_ERR("can't open %s", src);
		return -EIO;
	}

	struct replay_data *d = calloc(1, sizeof(*d));
	if (!d) {
		fclose(f);
		return -ENOMEM;
	}
	d->ifindex = config->pcap_rx.ifindex;

	struct mio_pcap_header hdr;
	int res = mio_pcap_parse_header(f, &hdr);
	if (res == 0)
		res = load(f, d);
	fclose(f);

	if (res == 0 && d->n_pkts == 0)
		res = -ENODATA;
	if (res != 0) {
		MLIB_LOG_ERR("failed to load %s: %d", src, res);
		free_data(d);
		return res;
	}

	mlib_get_rte(self)->data = d;
	return 0;
}

static int deinit(struct mlib_worker *worker, mlib_rte_handle_t self)
{
	(void)worker;
	struct mlib_rte *rte = mlib_get_rte(self);
	if (rte->data)
		free_data(rte->data);
	rte->data = NULL;
	return 0;
}

MLIB_NODE_REGISTER(pcap_replay_rx) = {
	.name = "pcap-replay-rx",
	.nexts = {[NODE_NEXT_DROP] = "drop", [NODE_NEXT_ETHERNET_INPUT] = "ethernet-input"},
	.type = MLIB_NODE_TYPE_INPUT,
	.process_frame = process_frame,
	.init = init,
	.deinit = deinit,
};

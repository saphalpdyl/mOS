/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mos/config.h"
#include "mos/io/pcap.h"
#include "mos/lib/core/pool.h"
#include "mos/lib/graph/node.h"
#include "mos/lib/graph/worker.h"

enum { NODE_NEXT_DROP, NODE_NEXT_PCAP_TX };

static uint32_t process_frame(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle,
			      mlib_frame_handle_t frame_handle)
{
	// input nodes don't have a frame_handle
	(void)frame_handle;

	struct mlib_rte *rte = mlib_get_rte(this_node_rte_handle);

	if (!rte->data) {
		return 0;
	}

	uint32_t n_sent = 0;
	for (uint32_t pkt_idx = 0; pkt_idx < MLIB_FRAME_MAX_SIZE; pkt_idx++) {
		int buf_idx = mlib_pool_alloc(worker->pool);
		if (buf_idx < 0) {
			break;
		}
		struct mio_pcap_pkt_record rec;

		int res = mio_pcap_read_record((FILE *)rte->data,
					       mlib_pool_get_buffer(worker->pool, buf_idx), &rec);
		if (res != 0) {
			mlib_pool_free(worker->pool, buf_idx);
			if (res == -EMSGSIZE) {

				continue;
			}

			break;
		}

		if (mlib_worker_node_send(worker, this_node_rte_handle, NODE_NEXT_PCAP_TX,
					  buf_idx) != 0) {
			break;
		}

		n_sent++;
	}

	return n_sent;
}

static int init(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle)
{
	struct mlib_rte *rte = mlib_get_rte(this_node_rte_handle);
	struct mos_config *config = worker->config;
	if (!config) {
		fprintf(stderr, "pcap_rx: failed to initialize config. no config\n");
		return -EINVAL;
	}

	struct mio_pcap_rx_config *pcap_rx_config = &config->pcap_rx;
	if (!pcap_rx_config->pcap_file_path)
		return -EINVAL;

	FILE *fptr = fopen(pcap_rx_config->pcap_file_path, "r");
	if (!fptr) {
		if (fclose(fptr) != 0) {
			fprintf(stderr, "pcap_rx: failed to close pcap file\n");
			rte->data = NULL;
			return -EIO;
		}
		fprintf(stderr, "pcap_rx: failed to open pcap file as specified in config\n");
		return -EINVAL;
	}

	struct mio_pcap_header hdr;
	if (mio_pcap_parse_header(fptr, &hdr) != 0) {
		fprintf(stderr, "pcap_rx: failed to read the header from file %s",
			pcap_rx_config->pcap_file_path);
		return -EINVAL;
	}

	rte->data = fptr;
	return 0;
}

static int deinit(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle)
{
	(void)worker;

	struct mlib_rte *rte = mlib_get_rte(this_node_rte_handle);

	if (!rte->data) {
		fprintf(stdout, "pcap_rx: WARN: no fptr existed during deinit\n");
		return 0;
	}

	FILE *fptr = rte->data;

	if (fclose(fptr) != 0) {
		fprintf(stderr, "pcap_rx: pcap file could not be closed %s\n", strerror(errno));
		return -EINVAL;
	}

	rte->data = NULL;

	return 0;
}

MLIB_NODE_REGISTER(pcap_rx) = {
	.name = "pcap-rx",
	.nexts = {[NODE_NEXT_DROP] = "drop", [NODE_NEXT_PCAP_TX] = "pcap-tx"},
	.type = MLIB_NODE_TYPE_INPUT,
	.process_frame = process_frame,
	.init = init,
	.deinit = deinit,
};
